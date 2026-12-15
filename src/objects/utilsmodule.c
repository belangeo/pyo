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
#include "interpolation.h"
#include "asigmodule.h"
#include "print.h"
#include "snap.h"
#include "interp.h"
#include "samp_hold.h"
#include "track_hold.h"
#include "compare.h"
#include "between.h"
#include "denorm.h"
#include "db_to_a.h"
#include "a_to_db.h"
#include "scale.h"
#include "cents_to_transpo.h"
#include "transpo_to_cents.h"
#include "m_to_f.h"
#include "f_to_m.h"
#include "m_to_t.h"
#include "resample.h"

#include <limits.h>

/************/
/* Print */
/************/
static int utils_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid utility processor control, list or stream.");
    }

    return -1;
}

static MYFLT * utils_samples(PyObject *arg, Py_ssize_t * count)
{
    if (!PyList_Check(arg) || PyList_GET_SIZE(arg) < 1)
    {
        PyErr_SetString(PyExc_ValueError, "Expected a nonempty list.");
        return NULL;
    }

    *count = PyList_GET_SIZE(arg);
    if (*count > INT_MAX || (size_t)*count > SIZE_MAX / sizeof(MYFLT))
    {
        PyErr_SetString(PyExc_ValueError, "Too many choices.");
        return NULL;
    }

    PyObject *snapshot = PyList_GetSlice(arg, 0, *count);
    MYFLT * values = PyMem_Malloc((size_t)*count * sizeof(*values));
    if (!snapshot || !values)
    {
        Py_XDECREF(snapshot);
        PyMem_Free(values);
        PyErr_NoMemory();
        return NULL;
    }

    for (Py_ssize_t i = 0; i < *count; i++)
    {
        values[i] = PyFloat_AsDouble(PyList_GET_ITEM(snapshot, i));
        if (PyErr_Occurred())
        {
            Py_DECREF(snapshot);
            PyMem_Free(values);
            return NULL;
        }
    }

    Py_DECREF(snapshot);

    return values;
}

/* Python provider ownership around native Print state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    PyObject *message;
    asig_print dsp;
} Print;

static void Print_compute(Print *self)
{
    PyObject *provider = Py_XNewRef(self->input.object);
    PyObject *stream = Py_XNewRef(self->input.stream);
    asig_print_process(&self->dsp);
    Py_XDECREF(stream);
    Py_XDECREF(provider);
}

static int Print_traverse(Print *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->message);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Print_clear(Print *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_print_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->message);
    Py_CLEAR(self->server);

    return 0;
}

static void Print_dealloc(Print *self)
{
    pyo_GC_UNTRACK(self);
    Print_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Print_getServer(Print *self)
{
    GET_SERVER
}

static PyObject * Print_getStream(Print *self)
{
    GET_STREAM
}

static PyObject * Print_play(Print *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Print_stop(Print *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static void Print_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_print_set_input(object, value, source));
}

static PyObject * Print_setInput(Print *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Print_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Print_get_input(Print *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Print_set_input(Print *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Print_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Print_setMethod(Print *self, PyObject *arg)
{
    long mode = PyLong_AsLong(arg);
    if (PyErr_Occurred() || mode < INT_MIN || mode > INT_MAX)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_OverflowError, "Utility mode must fit signed int.");
        }

        return NULL;
    }

    if (utils_error(asig_print_set_method(&self->dsp, (int)mode)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

/* Pin message storage across arbitrary stdout callback reentry. */
static void Print_report(void *object, asig_sample value)
{
    Print *self = object;
    PyObject *message = Py_NewRef(self->message);
    const char *text = PyUnicode_AsUTF8(message);
    if (!text)
    {
        PyErr_Print();
    }
    else if (!text[0])
    {
        PySys_WriteStdout("%f\n", value);
    }
    else
    {
        PySys_WriteStdout("%s : %f\n", text, value);
    }

    Py_DECREF(message);
}

static PyObject * Print_setMessage(Print *self, PyObject *arg)
{
    if (!PyUnicode_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError, "Print message must be a string.");
        return NULL;
    }

    if (!PyUnicode_AsUTF8(arg))
    {
        return NULL;
    }

    Py_INCREF(arg);
    Py_XSETREF(self->message, arg);
    Py_RETURN_NONE;
}

static PyObject * Print_setInterval(Print *self, PyObject *arg)
{
    MYFLT seconds = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || utils_error(asig_print_set_interval(&self->dsp, seconds)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Print_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_method = NULL;
    PyObject *arg_interval = NULL;
    PyObject *arg_message = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "method", "interval", "message", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOO",
        keywords,
        &arg_input,
        &arg_method,
        &arg_interval,
        &arg_message
    ))
    {
        return NULL;
    }

    Print *self = (Print *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_print_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->message = PyUnicode_FromString("");
    if (!self->message)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_print_set_reporter(&self->dsp, Print_report, self);
    if (arg_input)
    {
        PyObject *result = Print_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_method)
    {
        PyObject *result = Print_setMethod(self, arg_method);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_interval)
    {
        PyObject *result = Print_setInterval(self, arg_interval);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_message)
    {
        PyObject *result = Print_setMessage(self, arg_message);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Print_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef Print_getset[] =
{
    {"input", (getter)Print_get_input, (setter)Print_set_input, NULL, NULL},
    {NULL}
};

/* Python type metadata for Print_members. */
static PyMemberDef Print_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Print, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Print, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Print_methods. */
static PyMethodDef Print_methods[] =
{
    {"getServer", (PyCFunction)Print_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Print_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Print_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Print_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMethod", (PyCFunction)Print_setMethod, METH_O, "Sets the printing method."},
    {"setInterval", (PyCFunction)Print_setInterval, METH_O, "Sets the time interval."},
    {"setMessage", (PyCFunction)Print_setMessage, METH_O, "Sets the prefix message to print."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for PrintType_slots. */
static PyType_Slot PrintType_slots[] =
{
    {Py_tp_dealloc, Print_dealloc},
    {Py_tp_doc, "Print objects. Print the current value of the input object."},
    {Py_tp_traverse, Print_traverse},
    {Py_tp_clear, Print_clear},
    {Py_tp_methods, Print_methods},
    {Py_tp_members, Print_members},
    {Py_tp_getset, Print_getset},
    {Py_tp_new, Print_new},
    {0, NULL}
};

/* Python type metadata for PrintType_spec. */
static PyType_Spec PrintType_spec =
{
    "_pyo.Print_base",
    sizeof(Print),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PrintType_slots
};

PyTypeObject * PyoCreatePrintType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PrintType_spec, NULL);
}

/*********************************************************************************************/
/* Snap ********************************************************************************/
/*********************************************************************************************/
/* Python provider ownership around native Snap state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_snap dsp;
} Snap;

static void Snap_compute(Snap *self)
{
    asig_snap_process(&self->dsp);
}

static int Snap_traverse(Snap *self, visitproc visit, void *arg)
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

static int Snap_clear(Snap *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_snap_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Snap_dealloc(Snap *self)
{
    pyo_GC_UNTRACK(self);
    Snap_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Snap_getServer(Snap *self)
{
    GET_SERVER
}

static PyObject * Snap_getStream(Snap *self)
{
    GET_STREAM
}

static PyObject * Snap_play(Snap *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Snap_stop(Snap *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Snap_out(Snap *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Snap_setMul(Snap *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Snap_setAdd(Snap *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Snap_setSub(Snap *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Snap_setDiv(Snap *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Snap_multiply(Snap *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Snap_add(Snap *self, PyObject *arg)
{
    ADD
}

static PyObject * Snap_sub(Snap *self, PyObject *arg)
{
    SUB
}

static PyObject * Snap_div(Snap *self, PyObject *arg)
{
    DIV
}

static PyObject * Snap_inplace_multiply(Snap *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Snap_inplace_add(Snap *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Snap_inplace_sub(Snap *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Snap_inplace_div(Snap *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Snap_get_mul(Snap *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Snap_set_mul(Snap *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Snap_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Snap_get_add(Snap *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Snap_set_add(Snap *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Snap_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Snap_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_snap_set_input(object, value, source));
}

static PyObject * Snap_setInput(Snap *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Snap_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Snap_get_input(Snap *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Snap_set_input(Snap *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Snap_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Snap_setChoice(Snap *self, PyObject *arg)
{
    Py_ssize_t count;
    MYFLT * values = utils_samples(arg, &count);
    if (!values)
    {
        return NULL;
    }

    asig_status status = asig_snap_set_choice(&self->dsp, values, (size_t)count);
    PyMem_Free(values);
    if (utils_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Snap_setScale(Snap *self, PyObject *arg)
{
    long mode = PyLong_AsLong(arg);
    if (PyErr_Occurred() || mode < INT_MIN || mode > INT_MAX)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_OverflowError, "Utility mode must fit signed int.");
        }

        return NULL;
    }

    if (utils_error(asig_snap_set_scale(&self->dsp, (int)mode)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Snap_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_choice = NULL;
    PyObject *arg_scale = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "choice", "scale", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOO",
        keywords,
        &arg_input,
        &arg_choice,
        &arg_scale,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    Snap *self = (Snap *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_snap_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Snap_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_choice)
    {
        PyObject *result = Snap_setChoice(self, arg_choice);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_scale)
    {
        PyObject *result = Snap_setScale(self, arg_scale);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Snap_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Snap_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Snap_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef Snap_getset[] =
{
    {"input", (getter)Snap_get_input, (setter)Snap_set_input, NULL, NULL},
    {"mul", (getter)Snap_get_mul, (setter)Snap_set_mul, NULL, NULL},
    {"add", (getter)Snap_get_add, (setter)Snap_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Snap_members. */
static PyMemberDef Snap_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Snap, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Snap, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Snap_methods. */
static PyMethodDef Snap_methods[] =
{
    {"getServer", (PyCFunction)Snap_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Snap_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Snap_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Snap_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Snap_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setChoice", (PyCFunction)Snap_setChoice, METH_O, "Sets output scale."},
    {"setScale", (PyCFunction)Snap_setScale, METH_O, "Sets new portamento time."},
    {"setMul", (PyCFunction)Snap_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Snap_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Snap_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Snap_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for SnapType_slots. */
static PyType_Slot SnapType_slots[] =
{
    {Py_tp_dealloc, Snap_dealloc},
    {Py_tp_doc, "Snap objects. Snap input values on an arbitrary Midi scale."},
    {Py_tp_traverse, Snap_traverse},
    {Py_tp_clear, Snap_clear},
    {Py_tp_methods, Snap_methods},
    {Py_tp_members, Snap_members},
    {Py_nb_add, Snap_add},
    {Py_nb_subtract, Snap_sub},
    {Py_nb_multiply, Snap_multiply},
    {Py_nb_true_divide, Snap_div},
    {Py_nb_inplace_add, Snap_inplace_add},
    {Py_nb_inplace_subtract, Snap_inplace_sub},
    {Py_nb_inplace_multiply, Snap_inplace_multiply},
    {Py_nb_inplace_true_divide, Snap_inplace_div},
    {Py_tp_getset, Snap_getset},
    {Py_tp_new, Snap_new},
    {0, NULL}
};

/* Python type metadata for SnapType_spec. */
static PyType_Spec SnapType_spec =
{
    "_pyo.Snap_base",
    sizeof(Snap),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SnapType_slots
};

PyTypeObject * PyoCreateSnapType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SnapType_spec, NULL);
}

/************/
/* Interp */
/************/
/* Python provider ownership around native Interp state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter input2;
    AsigParameter interp;
    asig_interp dsp;
} Interp;

static void Interp_compute(Interp *self)
{
    asig_interp_process(&self->dsp);
}

static int Interp_traverse(Interp *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->input2.object);
    Py_VISIT(self->input2.stream);
    Py_VISIT(self->interp.object);
    Py_VISIT(self->interp.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Interp_clear(Interp *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_interp_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->input2);
    Asig_ClearParameter(&self->interp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Interp_dealloc(Interp *self)
{
    pyo_GC_UNTRACK(self);
    Interp_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Interp_getServer(Interp *self)
{
    GET_SERVER
}

static PyObject * Interp_getStream(Interp *self)
{
    GET_STREAM
}

static PyObject * Interp_play(Interp *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Interp_stop(Interp *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Interp_out(Interp *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Interp_setMul(Interp *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Interp_setAdd(Interp *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Interp_setSub(Interp *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Interp_setDiv(Interp *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Interp_multiply(Interp *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Interp_add(Interp *self, PyObject *arg)
{
    ADD
}

static PyObject * Interp_sub(Interp *self, PyObject *arg)
{
    SUB
}

static PyObject * Interp_div(Interp *self, PyObject *arg)
{
    DIV
}

static PyObject * Interp_inplace_multiply(Interp *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Interp_inplace_add(Interp *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Interp_inplace_sub(Interp *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Interp_inplace_div(Interp *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Interp_get_mul(Interp *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Interp_set_mul(Interp *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Interp_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Interp_get_add(Interp *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Interp_set_add(Interp *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Interp_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Interp_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_interp_set_input(object, value, source));
}

static PyObject * Interp_setInput(Interp *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Interp_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Interp_get_input(Interp *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Interp_set_input(Interp *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Interp_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Interp_apply_input2(void *object, double value, const asig_stream *source)
{
    utils_error(asig_interp_set_input2(object, value, source));
}

static PyObject * Interp_setInput2(Interp *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input2, Interp_apply_input2, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Interp_get_input2(Interp *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input2, 0);
}

static int Interp_set_input2(Interp *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Interp_setInput2(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Interp_apply_interp(void *object, double value, const asig_stream *source)
{
    utils_error(asig_interp_set_interp(object, value, source));
}

static PyObject * Interp_setInterp(Interp *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->interp, Interp_apply_interp, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Interp_get_interp(Interp *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->interp, self->dsp.interp);
}

static int Interp_set_interp(Interp *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Interp_setInterp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Interp_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_input2 = NULL;
    PyObject *arg_interp = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "input2", "interp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOO",
        keywords,
        &arg_input,
        &arg_input2,
        &arg_interp,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    Interp *self = (Interp *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_interp_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Interp_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_input2)
    {
        PyObject *result = Interp_setInput2(self, arg_input2);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_interp)
    {
        PyObject *result = Interp_setInterp(self, arg_interp);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Interp_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Interp_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Interp_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef Interp_getset[] =
{
    {"input", (getter)Interp_get_input, (setter)Interp_set_input, NULL, NULL},
    {"input2", (getter)Interp_get_input2, (setter)Interp_set_input2, NULL, NULL},
    {"interp", (getter)Interp_get_interp, (setter)Interp_set_interp, NULL, NULL},
    {"mul", (getter)Interp_get_mul, (setter)Interp_set_mul, NULL, NULL},
    {"add", (getter)Interp_get_add, (setter)Interp_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Interp_members. */
static PyMemberDef Interp_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Interp, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Interp, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Interp_methods. */
static PyMethodDef Interp_methods[] =
{
    {"getServer", (PyCFunction)Interp_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Interp_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Interp_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Interp_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Interp_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setInterp", (PyCFunction)Interp_setInterp, METH_O, "Sets filter cutoff interpuency in cycle per second."},
    {"setMul", (PyCFunction)Interp_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Interp_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Interp_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Interp_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for InterpType_slots. */
static PyType_Slot InterpType_slots[] =
{
    {Py_tp_dealloc, Interp_dealloc},
    {Py_tp_doc, "Interp objects. Interpolates between 2 audio streams."},
    {Py_tp_traverse, Interp_traverse},
    {Py_tp_clear, Interp_clear},
    {Py_tp_methods, Interp_methods},
    {Py_tp_members, Interp_members},
    {Py_nb_add, Interp_add},
    {Py_nb_subtract, Interp_sub},
    {Py_nb_multiply, Interp_multiply},
    {Py_nb_true_divide, Interp_div},
    {Py_nb_inplace_add, Interp_inplace_add},
    {Py_nb_inplace_subtract, Interp_inplace_sub},
    {Py_nb_inplace_multiply, Interp_inplace_multiply},
    {Py_nb_inplace_true_divide, Interp_inplace_div},
    {Py_tp_getset, Interp_getset},
    {Py_tp_new, Interp_new},
    {0, NULL}
};

/* Python type metadata for InterpType_spec. */
static PyType_Spec InterpType_spec =
{
    "_pyo.Interp_base",
    sizeof(Interp),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    InterpType_slots
};

PyTypeObject * PyoCreateInterpType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &InterpType_spec, NULL);
}

/************/
/* SampHold */
/************/
/* Python provider ownership around native SampHold state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter controlsig;
    AsigParameter value;
    asig_samp_hold dsp;
} SampHold;

static void SampHold_compute(SampHold *self)
{
    asig_samp_hold_process(&self->dsp);
}

static int SampHold_traverse(SampHold *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->controlsig.object);
    Py_VISIT(self->controlsig.stream);
    Py_VISIT(self->value.object);
    Py_VISIT(self->value.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int SampHold_clear(SampHold *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_samp_hold_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->controlsig);
    Asig_ClearParameter(&self->value);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void SampHold_dealloc(SampHold *self)
{
    pyo_GC_UNTRACK(self);
    SampHold_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * SampHold_getServer(SampHold *self)
{
    GET_SERVER
}

static PyObject * SampHold_getStream(SampHold *self)
{
    GET_STREAM
}

static PyObject * SampHold_play(SampHold *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * SampHold_stop(SampHold *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * SampHold_out(SampHold *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * SampHold_setMul(SampHold *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * SampHold_setAdd(SampHold *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * SampHold_setSub(SampHold *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * SampHold_setDiv(SampHold *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * SampHold_multiply(SampHold *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * SampHold_add(SampHold *self, PyObject *arg)
{
    ADD
}

static PyObject * SampHold_sub(SampHold *self, PyObject *arg)
{
    SUB
}

static PyObject * SampHold_div(SampHold *self, PyObject *arg)
{
    DIV
}

static PyObject * SampHold_inplace_multiply(SampHold *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * SampHold_inplace_add(SampHold *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * SampHold_inplace_sub(SampHold *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * SampHold_inplace_div(SampHold *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * SampHold_get_mul(SampHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SampHold_set_mul(SampHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SampHold_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * SampHold_get_add(SampHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SampHold_set_add(SampHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SampHold_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SampHold_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_samp_hold_set_input(object, value, source));
}

static PyObject * SampHold_setInput(SampHold *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, SampHold_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * SampHold_get_input(SampHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int SampHold_set_input(SampHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = SampHold_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SampHold_apply_controlsig(void *object, double value, const asig_stream *source)
{
    utils_error(asig_samp_hold_set_control(object, value, source));
}

static PyObject * SampHold_setControlSig(SampHold *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->controlsig, SampHold_apply_controlsig, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * SampHold_get_controlsig(SampHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->controlsig, 0);
}

static int SampHold_set_controlsig(SampHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = SampHold_setControlSig(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SampHold_apply_value(void *object, double value, const asig_stream *source)
{
    utils_error(asig_samp_hold_set_value(object, value, source));
}

static PyObject * SampHold_setValue(SampHold *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->value, SampHold_apply_value, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * SampHold_get_value(SampHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->value, self->dsp.value);
}

static int SampHold_set_value(SampHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = SampHold_setValue(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * SampHold_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_controlsig = NULL;
    PyObject *arg_value = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "controlsig", "value", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOO",
        keywords,
        &arg_input,
        &arg_controlsig,
        &arg_value,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    SampHold *self = (SampHold *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_samp_hold_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = SampHold_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_controlsig)
    {
        PyObject *result = SampHold_setControlSig(self, arg_controlsig);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_value)
    {
        PyObject *result = SampHold_setValue(self, arg_value);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = SampHold_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = SampHold_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(SampHold_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef SampHold_getset[] =
{
    {"input", (getter)SampHold_get_input, (setter)SampHold_set_input, NULL, NULL},
    {"controlsig", (getter)SampHold_get_controlsig, (setter)SampHold_set_controlsig, NULL, NULL},
    {"value", (getter)SampHold_get_value, (setter)SampHold_set_value, NULL, NULL},
    {"mul", (getter)SampHold_get_mul, (setter)SampHold_set_mul, NULL, NULL},
    {"add", (getter)SampHold_get_add, (setter)SampHold_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for SampHold_members. */
static PyMemberDef SampHold_members[] =
{
    {"server", T_OBJECT_EX, offsetof(SampHold, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(SampHold, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for SampHold_methods. */
static PyMethodDef SampHold_methods[] =
{
    {"getServer", (PyCFunction)SampHold_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)SampHold_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)SampHold_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)SampHold_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)SampHold_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setValue", (PyCFunction)SampHold_setValue, METH_O, "Sets trigger value."},
    {"setMul", (PyCFunction)SampHold_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)SampHold_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)SampHold_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)SampHold_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for SampHoldType_slots. */
static PyType_Slot SampHoldType_slots[] =
{
    {Py_tp_dealloc, SampHold_dealloc},
    {Py_tp_doc, "SampHold objects. SampHoldolates between 2 audio streams."},
    {Py_tp_traverse, SampHold_traverse},
    {Py_tp_clear, SampHold_clear},
    {Py_tp_methods, SampHold_methods},
    {Py_tp_members, SampHold_members},
    {Py_nb_add, SampHold_add},
    {Py_nb_subtract, SampHold_sub},
    {Py_nb_multiply, SampHold_multiply},
    {Py_nb_true_divide, SampHold_div},
    {Py_nb_inplace_add, SampHold_inplace_add},
    {Py_nb_inplace_subtract, SampHold_inplace_sub},
    {Py_nb_inplace_multiply, SampHold_inplace_multiply},
    {Py_nb_inplace_true_divide, SampHold_inplace_div},
    {Py_tp_getset, SampHold_getset},
    {Py_tp_new, SampHold_new},
    {0, NULL}
};

/* Python type metadata for SampHoldType_spec. */
static PyType_Spec SampHoldType_spec =
{
    "_pyo.SampHold_base",
    sizeof(SampHold),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SampHoldType_slots
};

PyTypeObject * PyoCreateSampHoldType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &SampHoldType_spec, NULL);
}

/************/
/* TrackHold */
/************/
/* Python provider ownership around native TrackHold state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter controlsig;
    AsigParameter value;
    asig_track_hold dsp;
} TrackHold;

static void TrackHold_compute(TrackHold *self)
{
    asig_track_hold_process(&self->dsp);
}

static int TrackHold_traverse(TrackHold *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->controlsig.object);
    Py_VISIT(self->controlsig.stream);
    Py_VISIT(self->value.object);
    Py_VISIT(self->value.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int TrackHold_clear(TrackHold *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_track_hold_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->controlsig);
    Asig_ClearParameter(&self->value);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TrackHold_dealloc(TrackHold *self)
{
    pyo_GC_UNTRACK(self);
    TrackHold_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TrackHold_getServer(TrackHold *self)
{
    GET_SERVER
}

static PyObject * TrackHold_getStream(TrackHold *self)
{
    GET_STREAM
}

static PyObject * TrackHold_play(TrackHold *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TrackHold_stop(TrackHold *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TrackHold_out(TrackHold *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * TrackHold_setMul(TrackHold *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrackHold_setAdd(TrackHold *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrackHold_setSub(TrackHold *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TrackHold_setDiv(TrackHold *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TrackHold_multiply(TrackHold *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TrackHold_add(TrackHold *self, PyObject *arg)
{
    ADD
}

static PyObject * TrackHold_sub(TrackHold *self, PyObject *arg)
{
    SUB
}

static PyObject * TrackHold_div(TrackHold *self, PyObject *arg)
{
    DIV
}

static PyObject * TrackHold_inplace_multiply(TrackHold *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TrackHold_inplace_add(TrackHold *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TrackHold_inplace_sub(TrackHold *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TrackHold_inplace_div(TrackHold *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TrackHold_get_mul(TrackHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TrackHold_set_mul(TrackHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrackHold_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrackHold_get_add(TrackHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TrackHold_set_add(TrackHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TrackHold_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrackHold_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_track_hold_set_input(object, value, source));
}

static PyObject * TrackHold_setInput(TrackHold *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TrackHold_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrackHold_get_input(TrackHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TrackHold_set_input(TrackHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = TrackHold_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrackHold_apply_controlsig(void *object, double value, const asig_stream *source)
{
    utils_error(asig_track_hold_set_control(object, value, source));
}

static PyObject * TrackHold_setControlSig(TrackHold *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->controlsig, TrackHold_apply_controlsig, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrackHold_get_controlsig(TrackHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->controlsig, 0);
}

static int TrackHold_set_controlsig(TrackHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = TrackHold_setControlSig(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TrackHold_apply_value(void *object, double value, const asig_stream *source)
{
    utils_error(asig_track_hold_set_value(object, value, source));
}

static PyObject * TrackHold_setValue(TrackHold *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->value, TrackHold_apply_value, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TrackHold_get_value(TrackHold *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->value, self->dsp.value);
}

static int TrackHold_set_value(TrackHold *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = TrackHold_setValue(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TrackHold_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_controlsig = NULL;
    PyObject *arg_value = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "controlsig", "value", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOO",
        keywords,
        &arg_input,
        &arg_controlsig,
        &arg_value,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    TrackHold *self = (TrackHold *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_track_hold_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TrackHold_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_controlsig)
    {
        PyObject *result = TrackHold_setControlSig(self, arg_controlsig);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_value)
    {
        PyObject *result = TrackHold_setValue(self, arg_value);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = TrackHold_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TrackHold_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TrackHold_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef TrackHold_getset[] =
{
    {"input", (getter)TrackHold_get_input, (setter)TrackHold_set_input, NULL, NULL},
    {"controlsig", (getter)TrackHold_get_controlsig, (setter)TrackHold_set_controlsig, NULL, NULL},
    {"value", (getter)TrackHold_get_value, (setter)TrackHold_set_value, NULL, NULL},
    {"mul", (getter)TrackHold_get_mul, (setter)TrackHold_set_mul, NULL, NULL},
    {"add", (getter)TrackHold_get_add, (setter)TrackHold_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TrackHold_members. */
static PyMemberDef TrackHold_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TrackHold, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TrackHold, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrackHold_methods. */
static PyMethodDef TrackHold_methods[] =
{
    {"getServer", (PyCFunction)TrackHold_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TrackHold_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TrackHold_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)TrackHold_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)TrackHold_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setValue", (PyCFunction)TrackHold_setValue, METH_O, "Sets trigger value."},
    {"setMul", (PyCFunction)TrackHold_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TrackHold_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TrackHold_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TrackHold_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TrackHoldType_slots. */
static PyType_Slot TrackHoldType_slots[] =
{
    {Py_tp_dealloc, TrackHold_dealloc},
    {Py_tp_doc, "TrackHold objects. Let pass and freeze an audio stream."},
    {Py_tp_traverse, TrackHold_traverse},
    {Py_tp_clear, TrackHold_clear},
    {Py_tp_methods, TrackHold_methods},
    {Py_tp_members, TrackHold_members},
    {Py_nb_add, TrackHold_add},
    {Py_nb_subtract, TrackHold_sub},
    {Py_nb_multiply, TrackHold_multiply},
    {Py_nb_true_divide, TrackHold_div},
    {Py_nb_inplace_add, TrackHold_inplace_add},
    {Py_nb_inplace_subtract, TrackHold_inplace_sub},
    {Py_nb_inplace_multiply, TrackHold_inplace_multiply},
    {Py_nb_inplace_true_divide, TrackHold_inplace_div},
    {Py_tp_getset, TrackHold_getset},
    {Py_tp_new, TrackHold_new},
    {0, NULL}
};

/* Python type metadata for TrackHoldType_spec. */
static PyType_Spec TrackHoldType_spec =
{
    "_pyo.TrackHold_base",
    sizeof(TrackHold),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TrackHoldType_slots
};

PyTypeObject * PyoCreateTrackHoldType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TrackHoldType_spec, NULL);
}

/************/
/* Compare */
/************/
/* Python provider ownership around native Compare state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter comp;
    asig_compare dsp;
} Compare;

static void Compare_compute(Compare *self)
{
    asig_compare_process(&self->dsp);
}

static int Compare_traverse(Compare *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->comp.object);
    Py_VISIT(self->comp.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Compare_clear(Compare *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_compare_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->comp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Compare_dealloc(Compare *self)
{
    pyo_GC_UNTRACK(self);
    Compare_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Compare_getServer(Compare *self)
{
    GET_SERVER
}

static PyObject * Compare_getStream(Compare *self)
{
    GET_STREAM
}

static PyObject * Compare_play(Compare *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Compare_stop(Compare *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Compare_setMul(Compare *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Compare_setAdd(Compare *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Compare_setSub(Compare *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Compare_setDiv(Compare *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Compare_multiply(Compare *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Compare_add(Compare *self, PyObject *arg)
{
    ADD
}

static PyObject * Compare_sub(Compare *self, PyObject *arg)
{
    SUB
}

static PyObject * Compare_div(Compare *self, PyObject *arg)
{
    DIV
}

static PyObject * Compare_inplace_multiply(Compare *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Compare_inplace_add(Compare *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Compare_inplace_sub(Compare *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Compare_inplace_div(Compare *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Compare_get_mul(Compare *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Compare_set_mul(Compare *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Compare_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Compare_get_add(Compare *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Compare_set_add(Compare *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Compare_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Compare_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_compare_set_input(object, value, source));
}

static PyObject * Compare_setInput(Compare *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Compare_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Compare_get_input(Compare *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Compare_set_input(Compare *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Compare_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Compare_apply_comp(void *object, double value, const asig_stream *source)
{
    utils_error(asig_compare_set_comp(object, value, source));
}

static PyObject * Compare_setComp(Compare *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->comp, Compare_apply_comp, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Compare_get_comp(Compare *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->comp, self->dsp.comp);
}

static int Compare_set_comp(Compare *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Compare_setComp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Compare_setMode(Compare *self, PyObject *arg)
{
    long mode = PyLong_AsLong(arg);
    if (PyErr_Occurred() || mode < INT_MIN || mode > INT_MAX)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_OverflowError, "Utility mode must fit signed int.");
        }

        return NULL;
    }

    if (utils_error(asig_compare_set_mode(&self->dsp, (int)mode)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Compare_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_comp = NULL;
    PyObject *arg_mode = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "comp", "mode", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "OO|OOO",
        keywords,
        &arg_input,
        &arg_comp,
        &arg_mode,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    Compare *self = (Compare *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_compare_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Compare_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_comp)
    {
        PyObject *result = Compare_setComp(self, arg_comp);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mode)
    {
        PyObject *result = Compare_setMode(self, arg_mode);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Compare_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Compare_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Compare_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef Compare_getset[] =
{
    {"input", (getter)Compare_get_input, (setter)Compare_set_input, NULL, NULL},
    {"comp", (getter)Compare_get_comp, (setter)Compare_set_comp, NULL, NULL},
    {"mul", (getter)Compare_get_mul, (setter)Compare_set_mul, NULL, NULL},
    {"add", (getter)Compare_get_add, (setter)Compare_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Compare_members. */
static PyMemberDef Compare_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Compare, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Compare, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Compare_methods. */
static PyMethodDef Compare_methods[] =
{
    {"getServer", (PyCFunction)Compare_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Compare_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Compare_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Compare_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setComp", (PyCFunction)Compare_setComp, METH_O, "Sets the comparison object."},
    {"setMode", (PyCFunction)Compare_setMode, METH_O, "Sets the comparison mode."},
    {"setMul", (PyCFunction)Compare_setMul, METH_O, "Sets mul factor."},
    {"setAdd", (PyCFunction)Compare_setAdd, METH_O, "Sets add factor."},
    {"setSub", (PyCFunction)Compare_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Compare_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CompareType_slots. */
static PyType_Slot CompareType_slots[] =
{
    {Py_tp_dealloc, Compare_dealloc},
    {Py_tp_doc, "Compare objects. Comparison between 2 audio streams."},
    {Py_tp_traverse, Compare_traverse},
    {Py_tp_clear, Compare_clear},
    {Py_tp_methods, Compare_methods},
    {Py_tp_members, Compare_members},
    {Py_nb_add, Compare_add},
    {Py_nb_subtract, Compare_sub},
    {Py_nb_multiply, Compare_multiply},
    {Py_nb_true_divide, Compare_div},
    {Py_nb_inplace_add, Compare_inplace_add},
    {Py_nb_inplace_subtract, Compare_inplace_sub},
    {Py_nb_inplace_multiply, Compare_inplace_multiply},
    {Py_nb_inplace_true_divide, Compare_inplace_div},
    {Py_tp_getset, Compare_getset},
    {Py_tp_new, Compare_new},
    {0, NULL}
};

/* Python type metadata for CompareType_spec. */
static PyType_Spec CompareType_spec =
{
    "_pyo.Compare_base",
    sizeof(Compare),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CompareType_slots
};

PyTypeObject * PyoCreateCompareType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CompareType_spec, NULL);
}

/*****************/
/** Between object **/
/*****************/

/* Python provider ownership around native Between state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter min;
    AsigParameter max;
    asig_between dsp;
} Between;

static void Between_compute(Between *self)
{
    asig_between_process(&self->dsp);
}

static int Between_traverse(Between *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->min.object);
    Py_VISIT(self->min.stream);
    Py_VISIT(self->max.object);
    Py_VISIT(self->max.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Between_clear(Between *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_between_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->min);
    Asig_ClearParameter(&self->max);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Between_dealloc(Between *self)
{
    pyo_GC_UNTRACK(self);
    Between_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Between_getServer(Between *self)
{
    GET_SERVER
}

static PyObject * Between_getStream(Between *self)
{
    GET_STREAM
}

static PyObject * Between_play(Between *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Between_stop(Between *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Between_out(Between *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Between_setMul(Between *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Between_setAdd(Between *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Between_setSub(Between *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Between_setDiv(Between *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Between_multiply(Between *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Between_add(Between *self, PyObject *arg)
{
    ADD
}

static PyObject * Between_sub(Between *self, PyObject *arg)
{
    SUB
}

static PyObject * Between_div(Between *self, PyObject *arg)
{
    DIV
}

static PyObject * Between_inplace_multiply(Between *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Between_inplace_add(Between *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Between_inplace_sub(Between *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Between_inplace_div(Between *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Between_get_mul(Between *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Between_set_mul(Between *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Between_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Between_get_add(Between *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Between_set_add(Between *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Between_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Between_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_between_set_input(object, value, source));
}

static PyObject * Between_setInput(Between *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Between_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Between_get_input(Between *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Between_set_input(Between *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Between_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Between_apply_min(void *object, double value, const asig_stream *source)
{
    utils_error(asig_between_set_min(object, value, source));
}

static PyObject * Between_setMin(Between *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->min, Between_apply_min, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Between_get_min(Between *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->min, self->dsp.min);
}

static int Between_set_min(Between *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Between_setMin(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Between_apply_max(void *object, double value, const asig_stream *source)
{
    utils_error(asig_between_set_max(object, value, source));
}

static PyObject * Between_setMax(Between *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->max, Between_apply_max, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Between_get_max(Between *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->max, self->dsp.max);
}

static int Between_set_max(Between *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Between_setMax(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Between_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_min = NULL;
    PyObject *arg_max = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "min", "max", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOO",
        keywords,
        &arg_input,
        &arg_min,
        &arg_max,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    Between *self = (Between *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_between_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Between_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_min)
    {
        PyObject *result = Between_setMin(self, arg_min);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_max)
    {
        PyObject *result = Between_setMax(self, arg_max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Between_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Between_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Between_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef Between_getset[] =
{
    {"input", (getter)Between_get_input, (setter)Between_set_input, NULL, NULL},
    {"min", (getter)Between_get_min, (setter)Between_set_min, NULL, NULL},
    {"max", (getter)Between_get_max, (setter)Between_set_max, NULL, NULL},
    {"mul", (getter)Between_get_mul, (setter)Between_set_mul, NULL, NULL},
    {"add", (getter)Between_get_add, (setter)Between_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Between_members. */
static PyMemberDef Between_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Between, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Between, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Between_methods. */
static PyMethodDef Between_methods[] =
{
    {"getServer", (PyCFunction)Between_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Between_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Between_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Between_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Between_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMin", (PyCFunction)Between_setMin, METH_O, "Sets the minimum value."},
    {"setMax", (PyCFunction)Between_setMax, METH_O, "Sets the maximum value."},
    {"setMul", (PyCFunction)Between_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Between_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Between_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Between_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for BetweenType_slots. */
static PyType_Slot BetweenType_slots[] =
{
    {Py_tp_dealloc, Between_dealloc},
    {
        Py_tp_doc, "Between objects. Outputs a trig if signal is between min and max values."
    }
    ,
    {Py_tp_traverse, Between_traverse},
    {Py_tp_clear, Between_clear},
    {Py_tp_methods, Between_methods},
    {Py_tp_members, Between_members},
    {Py_nb_add, Between_add},
    {Py_nb_subtract, Between_sub},
    {Py_nb_multiply, Between_multiply},
    {Py_nb_true_divide, Between_div},
    {Py_nb_inplace_add, Between_inplace_add},
    {Py_nb_inplace_subtract, Between_inplace_sub},
    {Py_nb_inplace_multiply, Between_inplace_multiply},
    {Py_nb_inplace_true_divide, Between_inplace_div},
    {Py_tp_getset, Between_getset},
    {Py_tp_new, Between_new},
    {0, NULL}
};

/* Python type metadata for BetweenType_spec. */
static PyType_Spec BetweenType_spec =
{
    "_pyo.Between_base",
    sizeof(Between),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    BetweenType_slots
};

PyTypeObject * PyoCreateBetweenType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &BetweenType_spec, NULL);
}

/************/
/* Denorm */
/************/
/* Python provider ownership around native Denorm state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_denorm dsp;
} Denorm;

static void Denorm_compute(Denorm *self)
{
    asig_denorm_process(&self->dsp);
}

static int Denorm_traverse(Denorm *self, visitproc visit, void *arg)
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

static int Denorm_clear(Denorm *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_denorm_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Denorm_dealloc(Denorm *self)
{
    pyo_GC_UNTRACK(self);
    Denorm_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Denorm_getServer(Denorm *self)
{
    GET_SERVER
}

static PyObject * Denorm_getStream(Denorm *self)
{
    GET_STREAM
}

static PyObject * Denorm_play(Denorm *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Denorm_stop(Denorm *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Denorm_out(Denorm *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Denorm_setMul(Denorm *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Denorm_setAdd(Denorm *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Denorm_setSub(Denorm *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Denorm_setDiv(Denorm *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Denorm_multiply(Denorm *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Denorm_add(Denorm *self, PyObject *arg)
{
    ADD
}

static PyObject * Denorm_sub(Denorm *self, PyObject *arg)
{
    SUB
}

static PyObject * Denorm_div(Denorm *self, PyObject *arg)
{
    DIV
}

static PyObject * Denorm_inplace_multiply(Denorm *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Denorm_inplace_add(Denorm *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Denorm_inplace_sub(Denorm *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Denorm_inplace_div(Denorm *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Denorm_get_mul(Denorm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Denorm_set_mul(Denorm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Denorm_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Denorm_get_add(Denorm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Denorm_set_add(Denorm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Denorm_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Denorm_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_denorm_set_input(object, value, source));
}

static PyObject * Denorm_setInput(Denorm *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Denorm_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Denorm_get_input(Denorm *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Denorm_set_input(Denorm *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Denorm_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Denorm_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &arg_input, &arg_mul, &arg_add))
    {
        return NULL;
    }

    Denorm *self = (Denorm *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_denorm_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Denorm_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Denorm_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Denorm_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    PyoModuleState * state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server, DENORM_ID);
    asig_denorm_set_random_state(&self->dsp, &state->rand_seed);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Denorm_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef Denorm_getset[] =
{
    {"input", (getter)Denorm_get_input, (setter)Denorm_set_input, NULL, NULL},
    {"mul", (getter)Denorm_get_mul, (setter)Denorm_set_mul, NULL, NULL},
    {"add", (getter)Denorm_get_add, (setter)Denorm_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Denorm_members. */
static PyMemberDef Denorm_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Denorm, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Denorm, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Denorm_methods. */
static PyMethodDef Denorm_methods[] =
{
    {"getServer", (PyCFunction)Denorm_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Denorm_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Denorm_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Denorm_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Denorm_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Denorm_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Denorm_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Denorm_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Denorm_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for DenormType_slots. */
static PyType_Slot DenormType_slots[] =
{
    {Py_tp_dealloc, Denorm_dealloc},
    {Py_tp_doc, "Denorm objects. Mixes low level noise to an input signal."},
    {Py_tp_traverse, Denorm_traverse},
    {Py_tp_clear, Denorm_clear},
    {Py_tp_methods, Denorm_methods},
    {Py_tp_members, Denorm_members},
    {Py_nb_add, Denorm_add},
    {Py_nb_subtract, Denorm_sub},
    {Py_nb_multiply, Denorm_multiply},
    {Py_nb_true_divide, Denorm_div},
    {Py_nb_inplace_add, Denorm_inplace_add},
    {Py_nb_inplace_subtract, Denorm_inplace_sub},
    {Py_nb_inplace_multiply, Denorm_inplace_multiply},
    {Py_nb_inplace_true_divide, Denorm_inplace_div},
    {Py_tp_getset, Denorm_getset},
    {Py_tp_new, Denorm_new},
    {0, NULL}
};

/* Python type metadata for DenormType_spec. */
static PyType_Spec DenormType_spec =
{
    "_pyo.Denorm_base",
    sizeof(Denorm),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    DenormType_slots
};

PyTypeObject * PyoCreateDenormType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &DenormType_spec, NULL);
}

/************/
/* DBToA */
/************/
/* Python provider ownership around native DBToA state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_db_to_a dsp;
} DBToA;

static void DBToA_compute(DBToA *self)
{
    asig_db_to_a_process(&self->dsp);
}

static int DBToA_traverse(DBToA *self, visitproc visit, void *arg)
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

static int DBToA_clear(DBToA *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_db_to_a_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void DBToA_dealloc(DBToA *self)
{
    pyo_GC_UNTRACK(self);
    DBToA_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * DBToA_getServer(DBToA *self)
{
    GET_SERVER
}

static PyObject * DBToA_getStream(DBToA *self)
{
    GET_STREAM
}

static PyObject * DBToA_play(DBToA *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * DBToA_stop(DBToA *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * DBToA_out(DBToA *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * DBToA_setMul(DBToA *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * DBToA_setAdd(DBToA *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * DBToA_setSub(DBToA *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * DBToA_setDiv(DBToA *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * DBToA_multiply(DBToA *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * DBToA_add(DBToA *self, PyObject *arg)
{
    ADD
}

static PyObject * DBToA_sub(DBToA *self, PyObject *arg)
{
    SUB
}

static PyObject * DBToA_div(DBToA *self, PyObject *arg)
{
    DIV
}

static PyObject * DBToA_inplace_multiply(DBToA *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * DBToA_inplace_add(DBToA *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * DBToA_inplace_sub(DBToA *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * DBToA_inplace_div(DBToA *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * DBToA_get_mul(DBToA *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int DBToA_set_mul(DBToA *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = DBToA_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * DBToA_get_add(DBToA *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int DBToA_set_add(DBToA *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = DBToA_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void DBToA_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_db_to_a_set_input(object, value, source));
}

static PyObject * DBToA_setInput(DBToA *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, DBToA_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * DBToA_get_input(DBToA *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int DBToA_set_input(DBToA *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = DBToA_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * DBToA_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &arg_input, &arg_mul, &arg_add))
    {
        return NULL;
    }

    DBToA *self = (DBToA *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_db_to_a_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = DBToA_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = DBToA_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = DBToA_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(DBToA_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef DBToA_getset[] =
{
    {"input", (getter)DBToA_get_input, (setter)DBToA_set_input, NULL, NULL},
    {"mul", (getter)DBToA_get_mul, (setter)DBToA_set_mul, NULL, NULL},
    {"add", (getter)DBToA_get_add, (setter)DBToA_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for DBToA_members. */
static PyMemberDef DBToA_members[] =
{
    {"server", T_OBJECT_EX, offsetof(DBToA, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(DBToA, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for DBToA_methods. */
static PyMethodDef DBToA_methods[] =
{
    {"getServer", (PyCFunction)DBToA_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)DBToA_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)DBToA_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)DBToA_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)DBToA_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)DBToA_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)DBToA_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)DBToA_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)DBToA_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for DBToAType_slots. */
static PyType_Slot DBToAType_slots[] =
{
    {Py_tp_dealloc, DBToA_dealloc},
    {Py_tp_doc, "DBToA objects. Converts dB value to amplitude value."},
    {Py_tp_traverse, DBToA_traverse},
    {Py_tp_clear, DBToA_clear},
    {Py_tp_methods, DBToA_methods},
    {Py_tp_members, DBToA_members},
    {Py_nb_add, DBToA_add},
    {Py_nb_subtract, DBToA_sub},
    {Py_nb_multiply, DBToA_multiply},
    {Py_nb_true_divide, DBToA_div},
    {Py_nb_inplace_add, DBToA_inplace_add},
    {Py_nb_inplace_subtract, DBToA_inplace_sub},
    {Py_nb_inplace_multiply, DBToA_inplace_multiply},
    {Py_nb_inplace_true_divide, DBToA_inplace_div},
    {Py_tp_getset, DBToA_getset},
    {Py_tp_new, DBToA_new},
    {0, NULL}
};

/* Python type metadata for DBToAType_spec. */
static PyType_Spec DBToAType_spec =
{
    "_pyo.DBToA_base",
    sizeof(DBToA),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    DBToAType_slots
};

PyTypeObject * PyoCreateDBToAType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &DBToAType_spec, NULL);
}

/************/
/* AToDB */
/************/
/* Python provider ownership around native AToDB state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_a_to_db dsp;
} AToDB;

static void AToDB_compute(AToDB *self)
{
    asig_a_to_db_process(&self->dsp);
}

static int AToDB_traverse(AToDB *self, visitproc visit, void *arg)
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

static int AToDB_clear(AToDB *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_a_to_db_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void AToDB_dealloc(AToDB *self)
{
    pyo_GC_UNTRACK(self);
    AToDB_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * AToDB_getServer(AToDB *self)
{
    GET_SERVER
}

static PyObject * AToDB_getStream(AToDB *self)
{
    GET_STREAM
}

static PyObject * AToDB_play(AToDB *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * AToDB_stop(AToDB *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * AToDB_out(AToDB *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * AToDB_setMul(AToDB *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * AToDB_setAdd(AToDB *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * AToDB_setSub(AToDB *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * AToDB_setDiv(AToDB *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * AToDB_multiply(AToDB *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * AToDB_add(AToDB *self, PyObject *arg)
{
    ADD
}

static PyObject * AToDB_sub(AToDB *self, PyObject *arg)
{
    SUB
}

static PyObject * AToDB_div(AToDB *self, PyObject *arg)
{
    DIV
}

static PyObject * AToDB_inplace_multiply(AToDB *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * AToDB_inplace_add(AToDB *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * AToDB_inplace_sub(AToDB *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * AToDB_inplace_div(AToDB *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * AToDB_get_mul(AToDB *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int AToDB_set_mul(AToDB *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = AToDB_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * AToDB_get_add(AToDB *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int AToDB_set_add(AToDB *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = AToDB_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void AToDB_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_a_to_db_set_input(object, value, source));
}

static PyObject * AToDB_setInput(AToDB *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, AToDB_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * AToDB_get_input(AToDB *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int AToDB_set_input(AToDB *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = AToDB_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * AToDB_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &arg_input, &arg_mul, &arg_add))
    {
        return NULL;
    }

    AToDB *self = (AToDB *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_a_to_db_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = AToDB_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = AToDB_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = AToDB_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(AToDB_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef AToDB_getset[] =
{
    {"input", (getter)AToDB_get_input, (setter)AToDB_set_input, NULL, NULL},
    {"mul", (getter)AToDB_get_mul, (setter)AToDB_set_mul, NULL, NULL},
    {"add", (getter)AToDB_get_add, (setter)AToDB_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for AToDB_members. */
static PyMemberDef AToDB_members[] =
{
    {"server", T_OBJECT_EX, offsetof(AToDB, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(AToDB, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for AToDB_methods. */
static PyMethodDef AToDB_methods[] =
{
    {"getServer", (PyCFunction)AToDB_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)AToDB_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)AToDB_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)AToDB_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)AToDB_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)AToDB_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)AToDB_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)AToDB_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)AToDB_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for AToDBType_slots. */
static PyType_Slot AToDBType_slots[] =
{
    {Py_tp_dealloc, AToDB_dealloc},
    {Py_tp_doc, "AToDB objects. Converts dB value to amplitude value."},
    {Py_tp_traverse, AToDB_traverse},
    {Py_tp_clear, AToDB_clear},
    {Py_tp_methods, AToDB_methods},
    {Py_tp_members, AToDB_members},
    {Py_nb_add, AToDB_add},
    {Py_nb_subtract, AToDB_sub},
    {Py_nb_multiply, AToDB_multiply},
    {Py_nb_true_divide, AToDB_div},
    {Py_nb_inplace_add, AToDB_inplace_add},
    {Py_nb_inplace_subtract, AToDB_inplace_sub},
    {Py_nb_inplace_multiply, AToDB_inplace_multiply},
    {Py_nb_inplace_true_divide, AToDB_inplace_div},
    {Py_tp_getset, AToDB_getset},
    {Py_tp_new, AToDB_new},
    {0, NULL}
};

/* Python type metadata for AToDBType_spec. */
static PyType_Spec AToDBType_spec =
{
    "_pyo.AToDB_base",
    sizeof(AToDB),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    AToDBType_slots
};

PyTypeObject * PyoCreateAToDBType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &AToDBType_spec, NULL);
}

/*********************************************************************************************/
/* Scale ********************************************************************************/
/*********************************************************************************************/
/* Python provider ownership around native Scale state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter inmin;
    AsigParameter inmax;
    AsigParameter outmin;
    AsigParameter outmax;
    AsigParameter exp;
    asig_scale dsp;
} Scale;

static void Scale_compute(Scale *self)
{
    asig_scale_process(&self->dsp);
}

static int Scale_traverse(Scale *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->inmin.object);
    Py_VISIT(self->inmin.stream);
    Py_VISIT(self->inmax.object);
    Py_VISIT(self->inmax.stream);
    Py_VISIT(self->outmin.object);
    Py_VISIT(self->outmin.stream);
    Py_VISIT(self->outmax.object);
    Py_VISIT(self->outmax.stream);
    Py_VISIT(self->exp.object);
    Py_VISIT(self->exp.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Scale_clear(Scale *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_scale_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->inmin);
    Asig_ClearParameter(&self->inmax);
    Asig_ClearParameter(&self->outmin);
    Asig_ClearParameter(&self->outmax);
    Asig_ClearParameter(&self->exp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Scale_dealloc(Scale *self)
{
    pyo_GC_UNTRACK(self);
    Scale_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Scale_getServer(Scale *self)
{
    GET_SERVER
}

static PyObject * Scale_getStream(Scale *self)
{
    GET_STREAM
}

static PyObject * Scale_play(Scale *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Scale_stop(Scale *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Scale_out(Scale *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Scale_setMul(Scale *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Scale_setAdd(Scale *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Scale_setSub(Scale *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Scale_setDiv(Scale *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Scale_multiply(Scale *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Scale_add(Scale *self, PyObject *arg)
{
    ADD
}

static PyObject * Scale_sub(Scale *self, PyObject *arg)
{
    SUB
}

static PyObject * Scale_div(Scale *self, PyObject *arg)
{
    DIV
}

static PyObject * Scale_inplace_multiply(Scale *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Scale_inplace_add(Scale *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Scale_inplace_sub(Scale *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Scale_inplace_div(Scale *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Scale_get_mul(Scale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Scale_set_mul(Scale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Scale_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Scale_get_add(Scale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Scale_set_add(Scale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Scale_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Scale_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_scale_set_input(object, value, source));
}

static PyObject * Scale_setInput(Scale *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Scale_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Scale_get_input(Scale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Scale_set_input(Scale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Scale_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Scale_apply_inmin(void *object, double value, const asig_stream *source)
{
    utils_error(asig_scale_set_in_min(object, value, source));
}

static PyObject * Scale_setInMin(Scale *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->inmin, Scale_apply_inmin, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Scale_get_inmin(Scale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->inmin, self->dsp.in_min);
}

static int Scale_set_inmin(Scale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Scale_setInMin(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Scale_apply_inmax(void *object, double value, const asig_stream *source)
{
    utils_error(asig_scale_set_in_max(object, value, source));
}

static PyObject * Scale_setInMax(Scale *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->inmax, Scale_apply_inmax, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Scale_get_inmax(Scale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->inmax, self->dsp.in_max);
}

static int Scale_set_inmax(Scale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Scale_setInMax(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Scale_apply_outmin(void *object, double value, const asig_stream *source)
{
    utils_error(asig_scale_set_out_min(object, value, source));
}

static PyObject * Scale_setOutMin(Scale *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->outmin, Scale_apply_outmin, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Scale_get_outmin(Scale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->outmin, self->dsp.out_min);
}

static int Scale_set_outmin(Scale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Scale_setOutMin(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Scale_apply_outmax(void *object, double value, const asig_stream *source)
{
    utils_error(asig_scale_set_out_max(object, value, source));
}

static PyObject * Scale_setOutMax(Scale *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->outmax, Scale_apply_outmax, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Scale_get_outmax(Scale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->outmax, self->dsp.out_max);
}

static int Scale_set_outmax(Scale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Scale_setOutMax(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Scale_apply_exp(void *object, double value, const asig_stream *source)
{
    utils_error(asig_scale_set_exp(object, value, source));
}

static PyObject * Scale_setExp(Scale *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->exp, Scale_apply_exp, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Scale_get_exp(Scale *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->exp, self->dsp.exp);
}

static int Scale_set_exp(Scale *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Scale_setExp(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Scale_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_inmin = NULL;
    PyObject *arg_inmax = NULL;
    PyObject *arg_outmin = NULL;
    PyObject *arg_outmax = NULL;
    PyObject *arg_exp = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "inmin", "inmax", "outmin", "outmax", "exp", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOOOO",
        keywords,
        &arg_input,
        &arg_inmin,
        &arg_inmax,
        &arg_outmin,
        &arg_outmax,
        &arg_exp,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    Scale *self = (Scale *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_scale_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Scale_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_inmin)
    {
        PyObject *result = Scale_setInMin(self, arg_inmin);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_inmax)
    {
        PyObject *result = Scale_setInMax(self, arg_inmax);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_outmin)
    {
        PyObject *result = Scale_setOutMin(self, arg_outmin);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_outmax)
    {
        PyObject *result = Scale_setOutMax(self, arg_outmax);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_exp)
    {
        PyObject *result = Scale_setExp(self, arg_exp);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Scale_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Scale_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Scale_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef Scale_getset[] =
{
    {"input", (getter)Scale_get_input, (setter)Scale_set_input, NULL, NULL},
    {"inmin", (getter)Scale_get_inmin, (setter)Scale_set_inmin, NULL, NULL},
    {"inmax", (getter)Scale_get_inmax, (setter)Scale_set_inmax, NULL, NULL},
    {"outmin", (getter)Scale_get_outmin, (setter)Scale_set_outmin, NULL, NULL},
    {"outmax", (getter)Scale_get_outmax, (setter)Scale_set_outmax, NULL, NULL},
    {"exp", (getter)Scale_get_exp, (setter)Scale_set_exp, NULL, NULL},
    {"mul", (getter)Scale_get_mul, (setter)Scale_set_mul, NULL, NULL},
    {"add", (getter)Scale_get_add, (setter)Scale_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Scale_members. */
static PyMemberDef Scale_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Scale, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Scale, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Scale_methods. */
static PyMethodDef Scale_methods[] =
{
    {"getServer", (PyCFunction)Scale_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Scale_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Scale_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Scale_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Scale_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setInMin", (PyCFunction)Scale_setInMin, METH_O, "Sets input minimum scaling value."},
    {"setInMax", (PyCFunction)Scale_setInMax, METH_O, "Sets input maximum scaling value."},
    {"setOutMin", (PyCFunction)Scale_setOutMin, METH_O, "Sets output minimum scaling value."},
    {"setOutMax", (PyCFunction)Scale_setOutMax, METH_O, "Sets output maximum scaling value."},
    {"setExp", (PyCFunction)Scale_setExp, METH_O, "Sets exponent factor."},
    {"setMul", (PyCFunction)Scale_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Scale_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Scale_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Scale_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for ScaleType_slots. */
static PyType_Slot ScaleType_slots[] =
{
    {Py_tp_dealloc, Scale_dealloc},
    {Py_tp_doc, "Scale objects. Scale input values on an arbitrary output scaling range."},
    {Py_tp_traverse, Scale_traverse},
    {Py_tp_clear, Scale_clear},
    {Py_tp_methods, Scale_methods},
    {Py_tp_members, Scale_members},
    {Py_nb_add, Scale_add},
    {Py_nb_subtract, Scale_sub},
    {Py_nb_multiply, Scale_multiply},
    {Py_nb_true_divide, Scale_div},
    {Py_nb_inplace_add, Scale_inplace_add},
    {Py_nb_inplace_subtract, Scale_inplace_sub},
    {Py_nb_inplace_multiply, Scale_inplace_multiply},
    {Py_nb_inplace_true_divide, Scale_inplace_div},
    {Py_tp_getset, Scale_getset},
    {Py_tp_new, Scale_new},
    {0, NULL}
};

/* Python type metadata for ScaleType_spec. */
static PyType_Spec ScaleType_spec =
{
    "_pyo.Scale_base",
    sizeof(Scale),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ScaleType_slots
};

PyTypeObject * PyoCreateScaleType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ScaleType_spec, NULL);
}

/************/
/* CentsToTranspo */
/************/
/* Python provider ownership around native CentsToTranspo state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_cents_to_transpo dsp;
} CentsToTranspo;

static void CentsToTranspo_compute(CentsToTranspo *self)
{
    asig_cents_to_transpo_process(&self->dsp);
}

static int CentsToTranspo_traverse(CentsToTranspo *self, visitproc visit, void *arg)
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

static int CentsToTranspo_clear(CentsToTranspo *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_cents_to_transpo_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void CentsToTranspo_dealloc(CentsToTranspo *self)
{
    pyo_GC_UNTRACK(self);
    CentsToTranspo_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * CentsToTranspo_getServer(CentsToTranspo *self)
{
    GET_SERVER
}

static PyObject * CentsToTranspo_getStream(CentsToTranspo *self)
{
    GET_STREAM
}

static PyObject * CentsToTranspo_play(CentsToTranspo *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * CentsToTranspo_stop(CentsToTranspo *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * CentsToTranspo_out(CentsToTranspo *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * CentsToTranspo_setMul(CentsToTranspo *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * CentsToTranspo_setAdd(CentsToTranspo *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * CentsToTranspo_setSub(CentsToTranspo *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * CentsToTranspo_setDiv(CentsToTranspo *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * CentsToTranspo_multiply(CentsToTranspo *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * CentsToTranspo_add(CentsToTranspo *self, PyObject *arg)
{
    ADD
}

static PyObject * CentsToTranspo_sub(CentsToTranspo *self, PyObject *arg)
{
    SUB
}

static PyObject * CentsToTranspo_div(CentsToTranspo *self, PyObject *arg)
{
    DIV
}

static PyObject * CentsToTranspo_inplace_multiply(CentsToTranspo *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * CentsToTranspo_inplace_add(CentsToTranspo *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * CentsToTranspo_inplace_sub(CentsToTranspo *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * CentsToTranspo_inplace_div(CentsToTranspo *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * CentsToTranspo_get_mul(CentsToTranspo *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int CentsToTranspo_set_mul(CentsToTranspo *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = CentsToTranspo_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * CentsToTranspo_get_add(CentsToTranspo *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int CentsToTranspo_set_add(CentsToTranspo *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = CentsToTranspo_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void CentsToTranspo_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_cents_to_transpo_set_input(object, value, source));
}

static PyObject * CentsToTranspo_setInput(CentsToTranspo *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, CentsToTranspo_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * CentsToTranspo_get_input(CentsToTranspo *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int CentsToTranspo_set_input(CentsToTranspo *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = CentsToTranspo_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * CentsToTranspo_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &arg_input, &arg_mul, &arg_add))
    {
        return NULL;
    }

    CentsToTranspo *self = (CentsToTranspo *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_cents_to_transpo_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = CentsToTranspo_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = CentsToTranspo_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = CentsToTranspo_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(CentsToTranspo_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef CentsToTranspo_getset[] =
{
    {"input", (getter)CentsToTranspo_get_input, (setter)CentsToTranspo_set_input, NULL, NULL},
    {"mul", (getter)CentsToTranspo_get_mul, (setter)CentsToTranspo_set_mul, NULL, NULL},
    {"add", (getter)CentsToTranspo_get_add, (setter)CentsToTranspo_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for CentsToTranspo_members. */
static PyMemberDef CentsToTranspo_members[] =
{
    {"server", T_OBJECT_EX, offsetof(CentsToTranspo, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(CentsToTranspo, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CentsToTranspo_methods. */
static PyMethodDef CentsToTranspo_methods[] =
{
    {"getServer", (PyCFunction)CentsToTranspo_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)CentsToTranspo_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)CentsToTranspo_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)CentsToTranspo_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)CentsToTranspo_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)CentsToTranspo_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)CentsToTranspo_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)CentsToTranspo_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)CentsToTranspo_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for CentsToTranspoType_slots. */
static PyType_Slot CentsToTranspoType_slots[] =
{
    {Py_tp_dealloc, CentsToTranspo_dealloc},
    {Py_tp_doc, "CentsToTranspo objects. Converts cents value to transposition factor."},
    {Py_tp_traverse, CentsToTranspo_traverse},
    {Py_tp_clear, CentsToTranspo_clear},
    {Py_tp_methods, CentsToTranspo_methods},
    {Py_tp_members, CentsToTranspo_members},
    {Py_nb_add, CentsToTranspo_add},
    {Py_nb_subtract, CentsToTranspo_sub},
    {Py_nb_multiply, CentsToTranspo_multiply},
    {Py_nb_true_divide, CentsToTranspo_div},
    {Py_nb_inplace_add, CentsToTranspo_inplace_add},
    {Py_nb_inplace_subtract, CentsToTranspo_inplace_sub},
    {Py_nb_inplace_multiply, CentsToTranspo_inplace_multiply},
    {Py_nb_inplace_true_divide, CentsToTranspo_inplace_div},
    {Py_tp_getset, CentsToTranspo_getset},
    {Py_tp_new, CentsToTranspo_new},
    {0, NULL}
};

/* Python type metadata for CentsToTranspoType_spec. */
static PyType_Spec CentsToTranspoType_spec =
{
    "_pyo.CentsToTranspo_base",
    sizeof(CentsToTranspo),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    CentsToTranspoType_slots
};

PyTypeObject * PyoCreateCentsToTranspoType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &CentsToTranspoType_spec, NULL);
}

/************/
/* TranspoToCents */
/************/
/* Python provider ownership around native TranspoToCents state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_transpo_to_cents dsp;
} TranspoToCents;

static void TranspoToCents_compute(TranspoToCents *self)
{
    asig_transpo_to_cents_process(&self->dsp);
}

static int TranspoToCents_traverse(TranspoToCents *self, visitproc visit, void *arg)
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

static int TranspoToCents_clear(TranspoToCents *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_transpo_to_cents_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void TranspoToCents_dealloc(TranspoToCents *self)
{
    pyo_GC_UNTRACK(self);
    TranspoToCents_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * TranspoToCents_getServer(TranspoToCents *self)
{
    GET_SERVER
}

static PyObject * TranspoToCents_getStream(TranspoToCents *self)
{
    GET_STREAM
}

static PyObject * TranspoToCents_play(TranspoToCents *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * TranspoToCents_stop(TranspoToCents *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * TranspoToCents_out(TranspoToCents *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * TranspoToCents_setMul(TranspoToCents *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * TranspoToCents_setAdd(TranspoToCents *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TranspoToCents_setSub(TranspoToCents *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * TranspoToCents_setDiv(TranspoToCents *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * TranspoToCents_multiply(TranspoToCents *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * TranspoToCents_add(TranspoToCents *self, PyObject *arg)
{
    ADD
}

static PyObject * TranspoToCents_sub(TranspoToCents *self, PyObject *arg)
{
    SUB
}

static PyObject * TranspoToCents_div(TranspoToCents *self, PyObject *arg)
{
    DIV
}

static PyObject * TranspoToCents_inplace_multiply(TranspoToCents *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * TranspoToCents_inplace_add(TranspoToCents *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * TranspoToCents_inplace_sub(TranspoToCents *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * TranspoToCents_inplace_div(TranspoToCents *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * TranspoToCents_get_mul(TranspoToCents *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int TranspoToCents_set_mul(TranspoToCents *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TranspoToCents_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TranspoToCents_get_add(TranspoToCents *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int TranspoToCents_set_add(TranspoToCents *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = TranspoToCents_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void TranspoToCents_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_transpo_to_cents_set_input(object, value, source));
}

static PyObject * TranspoToCents_setInput(TranspoToCents *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, TranspoToCents_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * TranspoToCents_get_input(TranspoToCents *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int TranspoToCents_set_input(TranspoToCents *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = TranspoToCents_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * TranspoToCents_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &arg_input, &arg_mul, &arg_add))
    {
        return NULL;
    }

    TranspoToCents *self = (TranspoToCents *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_transpo_to_cents_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = TranspoToCents_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = TranspoToCents_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = TranspoToCents_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(TranspoToCents_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef TranspoToCents_getset[] =
{
    {"input", (getter)TranspoToCents_get_input, (setter)TranspoToCents_set_input, NULL, NULL},
    {"mul", (getter)TranspoToCents_get_mul, (setter)TranspoToCents_set_mul, NULL, NULL},
    {"add", (getter)TranspoToCents_get_add, (setter)TranspoToCents_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for TranspoToCents_members. */
static PyMemberDef TranspoToCents_members[] =
{
    {"server", T_OBJECT_EX, offsetof(TranspoToCents, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(TranspoToCents, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TranspoToCents_methods. */
static PyMethodDef TranspoToCents_methods[] =
{
    {"getServer", (PyCFunction)TranspoToCents_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)TranspoToCents_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)TranspoToCents_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)TranspoToCents_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)TranspoToCents_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)TranspoToCents_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)TranspoToCents_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)TranspoToCents_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)TranspoToCents_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for TranspoToCentsType_slots. */
static PyType_Slot TranspoToCentsType_slots[] =
{
    {Py_tp_dealloc, TranspoToCents_dealloc},
    {Py_tp_doc, "TranspoToCents objects. Converts transposition factor to cents value."},
    {Py_tp_traverse, TranspoToCents_traverse},
    {Py_tp_clear, TranspoToCents_clear},
    {Py_tp_methods, TranspoToCents_methods},
    {Py_tp_members, TranspoToCents_members},
    {Py_nb_add, TranspoToCents_add},
    {Py_nb_subtract, TranspoToCents_sub},
    {Py_nb_multiply, TranspoToCents_multiply},
    {Py_nb_true_divide, TranspoToCents_div},
    {Py_nb_inplace_add, TranspoToCents_inplace_add},
    {Py_nb_inplace_subtract, TranspoToCents_inplace_sub},
    {Py_nb_inplace_multiply, TranspoToCents_inplace_multiply},
    {Py_nb_inplace_true_divide, TranspoToCents_inplace_div},
    {Py_tp_getset, TranspoToCents_getset},
    {Py_tp_new, TranspoToCents_new},
    {0, NULL}
};

/* Python type metadata for TranspoToCentsType_spec. */
static PyType_Spec TranspoToCentsType_spec =
{
    "_pyo.TranspoToCents_base",
    sizeof(TranspoToCents),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    TranspoToCentsType_slots
};

PyTypeObject * PyoCreateTranspoToCentsType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &TranspoToCentsType_spec, NULL);
}

/************/
/* MToF */
/************/

/* Python provider ownership around native MToF state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_m_to_f dsp;
} MToF;

static void MToF_compute(MToF *self)
{
    asig_m_to_f_process(&self->dsp);
}

static int MToF_traverse(MToF *self, visitproc visit, void *arg)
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

static int MToF_clear(MToF *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_m_to_f_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void MToF_dealloc(MToF *self)
{
    pyo_GC_UNTRACK(self);
    MToF_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MToF_getServer(MToF *self)
{
    GET_SERVER
}

static PyObject * MToF_getStream(MToF *self)
{
    GET_STREAM
}

static PyObject * MToF_play(MToF *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MToF_stop(MToF *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MToF_out(MToF *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MToF_setMul(MToF *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MToF_setAdd(MToF *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MToF_setSub(MToF *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MToF_setDiv(MToF *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MToF_multiply(MToF *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MToF_add(MToF *self, PyObject *arg)
{
    ADD
}

static PyObject * MToF_sub(MToF *self, PyObject *arg)
{
    SUB
}

static PyObject * MToF_div(MToF *self, PyObject *arg)
{
    DIV
}

static PyObject * MToF_inplace_multiply(MToF *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MToF_inplace_add(MToF *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MToF_inplace_sub(MToF *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MToF_inplace_div(MToF *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MToF_get_mul(MToF *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MToF_set_mul(MToF *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MToF_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MToF_get_add(MToF *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MToF_set_add(MToF *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MToF_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MToF_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_m_to_f_set_input(object, value, source));
}

static PyObject * MToF_setInput(MToF *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, MToF_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * MToF_get_input(MToF *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int MToF_set_input(MToF *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = MToF_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MToF_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &arg_input, &arg_mul, &arg_add))
    {
        return NULL;
    }

    MToF *self = (MToF *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_m_to_f_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = MToF_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = MToF_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = MToF_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MToF_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef MToF_getset[] =
{
    {"input", (getter)MToF_get_input, (setter)MToF_set_input, NULL, NULL},
    {"mul", (getter)MToF_get_mul, (setter)MToF_set_mul, NULL, NULL},
    {"add", (getter)MToF_get_add, (setter)MToF_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MToF_members. */
static PyMemberDef MToF_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MToF, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MToF, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MToF_methods. */
static PyMethodDef MToF_methods[] =
{
    {"getServer", (PyCFunction)MToF_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MToF_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MToF_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MToF_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)MToF_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)MToF_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MToF_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MToF_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MToF_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MToFType_slots. */
static PyType_Slot MToFType_slots[] =
{
    {Py_tp_dealloc, MToF_dealloc},
    {Py_tp_doc, "MToF objects. Converts midi notes to frequency."},
    {Py_tp_traverse, MToF_traverse},
    {Py_tp_clear, MToF_clear},
    {Py_tp_methods, MToF_methods},
    {Py_tp_members, MToF_members},
    {Py_nb_add, MToF_add},
    {Py_nb_subtract, MToF_sub},
    {Py_nb_multiply, MToF_multiply},
    {Py_nb_true_divide, MToF_div},
    {Py_nb_inplace_add, MToF_inplace_add},
    {Py_nb_inplace_subtract, MToF_inplace_sub},
    {Py_nb_inplace_multiply, MToF_inplace_multiply},
    {Py_nb_inplace_true_divide, MToF_inplace_div},
    {Py_tp_getset, MToF_getset},
    {Py_tp_new, MToF_new},
    {0, NULL}
};

/* Python type metadata for MToFType_spec. */
static PyType_Spec MToFType_spec =
{
    "_pyo.MToF_base",
    sizeof(MToF),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MToFType_slots
};

PyTypeObject * PyoCreateMToFType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MToFType_spec, NULL);
}

/************/
/* FToM */
/************/
/* Python provider ownership around native FToM state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_f_to_m dsp;
} FToM;

static void FToM_compute(FToM *self)
{
    asig_f_to_m_process(&self->dsp);
}

static int FToM_traverse(FToM *self, visitproc visit, void *arg)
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

static int FToM_clear(FToM *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_f_to_m_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void FToM_dealloc(FToM *self)
{
    pyo_GC_UNTRACK(self);
    FToM_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * FToM_getServer(FToM *self)
{
    GET_SERVER
}

static PyObject * FToM_getStream(FToM *self)
{
    GET_STREAM
}

static PyObject * FToM_play(FToM *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * FToM_stop(FToM *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * FToM_out(FToM *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * FToM_setMul(FToM *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * FToM_setAdd(FToM *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * FToM_setSub(FToM *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * FToM_setDiv(FToM *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * FToM_multiply(FToM *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * FToM_add(FToM *self, PyObject *arg)
{
    ADD
}

static PyObject * FToM_sub(FToM *self, PyObject *arg)
{
    SUB
}

static PyObject * FToM_div(FToM *self, PyObject *arg)
{
    DIV
}

static PyObject * FToM_inplace_multiply(FToM *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * FToM_inplace_add(FToM *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * FToM_inplace_sub(FToM *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * FToM_inplace_div(FToM *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * FToM_get_mul(FToM *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int FToM_set_mul(FToM *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = FToM_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * FToM_get_add(FToM *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int FToM_set_add(FToM *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = FToM_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void FToM_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_f_to_m_set_input(object, value, source));
}

static PyObject * FToM_setInput(FToM *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, FToM_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * FToM_get_input(FToM *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int FToM_set_input(FToM *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = FToM_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * FToM_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OO", keywords, &arg_input, &arg_mul, &arg_add))
    {
        return NULL;
    }

    FToM *self = (FToM *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_f_to_m_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = FToM_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = FToM_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = FToM_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(FToM_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef FToM_getset[] =
{
    {"input", (getter)FToM_get_input, (setter)FToM_set_input, NULL, NULL},
    {"mul", (getter)FToM_get_mul, (setter)FToM_set_mul, NULL, NULL},
    {"add", (getter)FToM_get_add, (setter)FToM_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for FToM_members. */
static PyMemberDef FToM_members[] =
{
    {"server", T_OBJECT_EX, offsetof(FToM, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(FToM, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for FToM_methods. */
static PyMethodDef FToM_methods[] =
{
    {"getServer", (PyCFunction)FToM_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)FToM_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)FToM_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)FToM_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)FToM_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMul", (PyCFunction)FToM_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)FToM_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)FToM_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)FToM_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for FToMType_slots. */
static PyType_Slot FToMType_slots[] =
{
    {Py_tp_dealloc, FToM_dealloc},
    {Py_tp_doc, "FToM objects. Converts frequency to midi note."},
    {Py_tp_traverse, FToM_traverse},
    {Py_tp_clear, FToM_clear},
    {Py_tp_methods, FToM_methods},
    {Py_tp_members, FToM_members},
    {Py_nb_add, FToM_add},
    {Py_nb_subtract, FToM_sub},
    {Py_nb_multiply, FToM_multiply},
    {Py_nb_true_divide, FToM_div},
    {Py_nb_inplace_add, FToM_inplace_add},
    {Py_nb_inplace_subtract, FToM_inplace_sub},
    {Py_nb_inplace_multiply, FToM_inplace_multiply},
    {Py_nb_inplace_true_divide, FToM_inplace_div},
    {Py_tp_getset, FToM_getset},
    {Py_tp_new, FToM_new},
    {0, NULL}
};

/* Python type metadata for FToMType_spec. */
static PyType_Spec FToMType_spec =
{
    "_pyo.FToM_base",
    sizeof(FToM),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    FToMType_slots
};

PyTypeObject * PyoCreateFToMType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &FToMType_spec, NULL);
}

/************/
/* MToT */
/************/
/* Python provider ownership around native MToT state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_m_to_t dsp;
} MToT;

static void MToT_compute(MToT *self)
{
    asig_m_to_t_process(&self->dsp);
}

static int MToT_traverse(MToT *self, visitproc visit, void *arg)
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

static int MToT_clear(MToT *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_m_to_t_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void MToT_dealloc(MToT *self)
{
    pyo_GC_UNTRACK(self);
    MToT_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MToT_getServer(MToT *self)
{
    GET_SERVER
}

static PyObject * MToT_getStream(MToT *self)
{
    GET_STREAM
}

static PyObject * MToT_play(MToT *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MToT_stop(MToT *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MToT_out(MToT *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MToT_setMul(MToT *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MToT_setAdd(MToT *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MToT_setSub(MToT *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MToT_setDiv(MToT *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MToT_multiply(MToT *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MToT_add(MToT *self, PyObject *arg)
{
    ADD
}

static PyObject * MToT_sub(MToT *self, PyObject *arg)
{
    SUB
}

static PyObject * MToT_div(MToT *self, PyObject *arg)
{
    DIV
}

static PyObject * MToT_inplace_multiply(MToT *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MToT_inplace_add(MToT *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MToT_inplace_sub(MToT *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MToT_inplace_div(MToT *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MToT_get_mul(MToT *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MToT_set_mul(MToT *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MToT_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MToT_get_add(MToT *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MToT_set_add(MToT *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MToT_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void MToT_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_m_to_t_set_input(object, value, source));
}

static PyObject * MToT_setInput(MToT *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, MToT_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * MToT_get_input(MToT *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int MToT_set_input(MToT *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = MToT_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MToT_setCentralKey(MToT *self, PyObject *arg)
{
    MYFLT key = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || utils_error(asig_m_to_t_set_central_key(&self->dsp, key)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * MToT_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_centralkey = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "centralkey", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOO", keywords, &arg_input, &arg_centralkey, &arg_mul, &arg_add))
    {
        return NULL;
    }

    MToT *self = (MToT *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_m_to_t_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = MToT_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_centralkey)
    {
        PyObject *result = MToT_setCentralKey(self, arg_centralkey);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = MToT_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = MToT_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MToT_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef MToT_getset[] =
{
    {"input", (getter)MToT_get_input, (setter)MToT_set_input, NULL, NULL},
    {"mul", (getter)MToT_get_mul, (setter)MToT_set_mul, NULL, NULL},
    {"add", (getter)MToT_get_add, (setter)MToT_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MToT_members. */
static PyMemberDef MToT_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MToT, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MToT, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MToT_methods. */
static PyMethodDef MToT_methods[] =
{
    {"getServer", (PyCFunction)MToT_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MToT_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MToT_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MToT_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)MToT_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setCentralKey", (PyCFunction)MToT_setCentralKey, METH_O, "Sets the central key."},
    {"setMul", (PyCFunction)MToT_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MToT_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MToT_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MToT_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MToTType_slots. */
static PyType_Slot MToTType_slots[] =
{
    {Py_tp_dealloc, MToT_dealloc},
    {Py_tp_doc, "MToT objects. Converts midi notes to transposition factor."},
    {Py_tp_traverse, MToT_traverse},
    {Py_tp_clear, MToT_clear},
    {Py_tp_methods, MToT_methods},
    {Py_tp_members, MToT_members},
    {Py_nb_add, MToT_add},
    {Py_nb_subtract, MToT_sub},
    {Py_nb_multiply, MToT_multiply},
    {Py_nb_true_divide, MToT_div},
    {Py_nb_inplace_add, MToT_inplace_add},
    {Py_nb_inplace_subtract, MToT_inplace_sub},
    {Py_nb_inplace_multiply, MToT_inplace_multiply},
    {Py_nb_inplace_true_divide, MToT_inplace_div},
    {Py_tp_getset, MToT_getset},
    {Py_tp_new, MToT_new},
    {0, NULL}
};

/* Python type metadata for MToTType_spec. */
static PyType_Spec MToTType_spec =
{
    "_pyo.MToT_base",
    sizeof(MToT),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MToTType_slots
};

PyTypeObject * PyoCreateMToTType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MToTType_spec, NULL);
}

/************/
/* Resample */
/************/
/* Python provider ownership around native Resample state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_resample dsp;
} Resample;

static void Resample_compute(Resample *self)
{
    asig_resample_process(&self->dsp);
}

static int Resample_traverse(Resample *self, visitproc visit, void *arg)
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

static int Resample_clear(Resample *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_resample_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Resample_dealloc(Resample *self)
{
    pyo_GC_UNTRACK(self);
    Resample_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Resample_getServer(Resample *self)
{
    GET_SERVER
}

static PyObject * Resample_getStream(Resample *self)
{
    GET_STREAM
}

static PyObject * Resample_play(Resample *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Resample_stop(Resample *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Resample_out(Resample *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Resample_setMul(Resample *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Resample_setAdd(Resample *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Resample_setSub(Resample *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Resample_setDiv(Resample *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Resample_multiply(Resample *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Resample_add(Resample *self, PyObject *arg)
{
    ADD
}

static PyObject * Resample_sub(Resample *self, PyObject *arg)
{
    SUB
}

static PyObject * Resample_div(Resample *self, PyObject *arg)
{
    DIV
}

static PyObject * Resample_inplace_multiply(Resample *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Resample_inplace_add(Resample *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Resample_inplace_sub(Resample *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Resample_inplace_div(Resample *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Resample_get_mul(Resample *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Resample_set_mul(Resample *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Resample_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Resample_get_add(Resample *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Resample_set_add(Resample *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Resample_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Resample_apply_input(void *object, double value, const asig_stream *source)
{
    utils_error(asig_resample_set_input(object, value, source));
}

static PyObject * Resample_setInput(Resample *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Resample_apply_input, &self->dsp, self->dsp.input_frames);
}

static PyObject * Resample_get_input(Resample *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Resample_set_input(Resample *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a utility processor control.");
        return -1;
    }

    PyObject *result = Resample_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Resample_setMode(Resample *self, PyObject *arg)
{
    long mode = PyLong_AsLong(arg);
    if (PyErr_Occurred() || mode < INT_MIN || mode > INT_MAX)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_OverflowError, "Utility mode must fit signed int.");
        }

        return NULL;
    }

    if (utils_error(asig_resample_set_mode(&self->dsp, (int)mode)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * Resample_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_mode = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted Python constructor keyword order. */
    static char *keywords[] = {"input", "mode", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOO", keywords, &arg_input, &arg_mode, &arg_mul, &arg_add))
    {
        return NULL;
    }

    long mode = arg_mode ? PyLong_AsLong(arg_mode) : 1;
    if (PyErr_Occurred() || mode < 0 || mode > INT_MAX)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "Invalid resampling mode.");
        }

        return NULL;
    }

    Resample *self = (Resample *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (utils_error(asig_resample_init_from_server(&self->dsp, &((Server *)self->server)->dsp, (int)mode, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (arg_input)
    {
        PyObject *result = Resample_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = Resample_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = Resample_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Resample_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed source and arithmetic controls. */
static PyGetSetDef Resample_getset[] =
{
    {"input", (getter)Resample_get_input, (setter)Resample_set_input, NULL, NULL},
    {"mul", (getter)Resample_get_mul, (setter)Resample_set_mul, NULL, NULL},
    {"add", (getter)Resample_get_add, (setter)Resample_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Resample_members. */
static PyMemberDef Resample_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Resample, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Resample, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Resample_methods. */
static PyMethodDef Resample_methods[] =
{
    {"getServer", (PyCFunction)Resample_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Resample_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Resample_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Resample_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"out", (PyCFunction)Resample_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"setMode", (PyCFunction)Resample_setMode, METH_O, "Sets mode factor."},
    {"setMul", (PyCFunction)Resample_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Resample_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Resample_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Resample_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for ResampleType_slots. */
static PyType_Slot ResampleType_slots[] =
{
    {Py_tp_dealloc, Resample_dealloc},
    {Py_tp_doc, "Resample objects. Performs resampling of an audio signal."},
    {Py_tp_traverse, Resample_traverse},
    {Py_tp_clear, Resample_clear},
    {Py_tp_methods, Resample_methods},
    {Py_tp_members, Resample_members},
    {Py_nb_add, Resample_add},
    {Py_nb_subtract, Resample_sub},
    {Py_nb_multiply, Resample_multiply},
    {Py_nb_true_divide, Resample_div},
    {Py_nb_inplace_add, Resample_inplace_add},
    {Py_nb_inplace_subtract, Resample_inplace_sub},
    {Py_nb_inplace_multiply, Resample_inplace_multiply},
    {Py_nb_inplace_true_divide, Resample_inplace_div},
    {Py_tp_getset, Resample_getset},
    {Py_tp_new, Resample_new},
    {0, NULL}
};

/* Python type metadata for ResampleType_spec. */
static PyType_Spec ResampleType_spec =
{
    "_pyo.Resample_base",
    sizeof(Resample),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ResampleType_slots
};

PyTypeObject * PyoCreateResampleType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ResampleType_spec, NULL);
}
