/*************************************************************************
 * Copyright 2010 Olivier Belanger                                        *
 *                                                                        *
 * This file is part of pyo, a python module to help digital signal       *
 * processing script creation.                                            *
 *                                                                        *
 * pyo is free software: you can redistribute it and/or modify            *
 * it under the terms of the GNU General Public License as published by   *
 * the Free Software Foundation, either version 3 of the License, or      *
 * (at your option) any later version.                                    *
 *                                                                        *
 * pyo is distributed in the hope that it will be useful,                 *
 * but WITHOUT ANY WARRANTY; without even the implied warranty of         *
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the          *
 * GNU General Public License for more details.                           *
 *                                                                        *
 * You should have received a copy of the GNU General Public License      *
 * along with pyo.  If not, see <http://www.gnu.org/licenses/>.           *
 *************************************************************************/

#include <Python.h>

#include "pyomodule.h"
#include "asigmodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "structmember.h"

#include <math.h>
#include <string.h>

/* Native callback owner contains no Python state. */
static void gain_process_callback(void *object)
{
    asig_gain_process(object);
}

asig_status asig_gain_init(asig_gain *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, gain_process_callback, self);
    if (status == ASIG_OK)
    {
        self->db = .5;
        self->last_db = -130;
    }

    return status;
}

asig_status asig_gain_set_input(asig_gain *self, const asig_stream *input)
{
    if (!self || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_gain_set_db(asig_gain *self, double db, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->db = db;
    self->db_stream = source;

    return ASIG_OK;
}

void asig_gain_process(asig_gain *self)
{
    if (!self->input)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    for (int i = 0; i < self->base.bufsize; i++)
    {
        asig_sample db = self->db_stream ? self->db_stream->data[i] : (asig_sample)self->db;
        if (db <= -120)
        {
            db = -120;
        }

        if (db != self->last_db)
        {
            self->last_db = db;
#ifdef ASIG_USE_DOUBLE
            self->gain_factor = pow(10.0, db * .05);
#else
            self->gain_factor = powf(10.0, db * .05);
#endif // ASIG_USE_DOUBLE
        }

        self->base.data[i] = self->input->data[i] * self->gain_factor;
    }

    self->base.postprocess(&self->base);
}

void asig_gain_destroy(asig_gain *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

/* Python references own providers; all sample processing belongs to asig_gain. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter db;
    asig_gain dsp;
} Gain;

/* Convert native status before replacing any Python owners. */
static int gain_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid Gain dimensions or stream connection.");
    }

    return -1;
}

static void Gain_compute(Gain *self)
{
    asig_gain_process(&self->dsp);
}

static int Gain_traverse(Gain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->db.object);
    Py_VISIT(self->db.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Gain_clear(Gain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_gain_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->db);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Gain_dealloc(Gain *self)
{
    pyo_GC_UNTRACK(self);
    Gain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Gain_getServer(Gain *self)
{
    GET_SERVER
}

static PyObject * Gain_getStream(Gain *self)
{
    GET_STREAM
}

static PyObject * Gain_setMul(Gain *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Gain_setAdd(Gain *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Gain_setSub(Gain *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Gain_setDiv(Gain *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Gain_play(Gain *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Gain_out(Gain *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Gain_stop(Gain *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Gain_multiply(Gain *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Gain_add(Gain *self, PyObject *arg)
{
    ADD
}

static PyObject * Gain_sub(Gain *self, PyObject *arg)
{
    SUB
}

static PyObject * Gain_div(Gain *self, PyObject *arg)
{
    DIV
}

static PyObject * Gain_inplace_multiply(Gain *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Gain_inplace_add(Gain *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Gain_inplace_sub(Gain *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Gain_inplace_div(Gain *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Gain_get_mul(Gain *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Gain_set_mul(Gain *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Gain_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Gain_get_add(Gain *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Gain_set_add(Gain *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Gain_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Gain_apply_input(void *object, double value, const asig_stream *source)
{
    (void)value;
    gain_error(asig_gain_set_input(object, source));
}

static PyObject * Gain_setInput(Gain *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, Gain_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Gain_get_input(Gain *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int Gain_set_input(Gain *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete Gain controls.");
        return -1;
    }

    PyObject *result = Gain_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Gain_apply_db(void *object, double value, const asig_stream *source)
{
    gain_error(asig_gain_set_db(object, value, source));
}

static PyObject * Gain_setDB(Gain *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->db, Gain_apply_db, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * Gain_get_db(Gain *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->db, self->dsp.db);
}

static int Gain_set_db(Gain *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete Gain controls.");
        return -1;
    }

    PyObject *result = Gain_setDB(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Gain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *db = NULL, *mul = NULL, *add = NULL;
    /* Existing gain constructor keyword order. */
    static char * keywords[] = {"input", "db", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|OOO", keywords, &input, &db, &mul, &add))
    {
        return NULL;
    }

    Gain *self = (Gain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (gain_error(
        asig_gain_init( &self->dsp, asig_server_get_sample_rate(server), asig_server_get_buffer_size(server), NULL )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setInput", input);
    if (db)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setDB", db);
    }

    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Gain_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked Python controls and native arithmetic properties. */
static PyGetSetDef Gain_getset[] =
{
    {"input", (getter)Gain_get_input, (setter)Gain_set_input, NULL, NULL},
    {"db", (getter)Gain_get_db, (setter)Gain_set_db, NULL, NULL},
    {"mul", (getter)Gain_get_mul, (setter)Gain_set_mul, NULL, NULL},
    {"add", (getter)Gain_get_add, (setter)Gain_set_add, NULL, NULL},
    {NULL}
};

static PyMemberDef Gain_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Gain, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Gain, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/**********************************************************************
Object's method descriptors. Here should appear every methods needed to
be exposed to the python interpreter, casted to PyCFunction.
Registered as "tp_methods".
**********************************************************************/
static PyMethodDef Gain_methods[] =
{
    {"setInput", (PyCFunction)Gain_setInput, METH_O, "Replace checked audio input."},
    {"getServer", (PyCFunction)Gain_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Gain_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Gain_play, METH_VARARGS | METH_KEYWORDS, "Starts dbuting without sending sound to soundcard."},
    {"out", (PyCFunction)Gain_out, METH_VARARGS | METH_KEYWORDS, "Starts dbuting and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Gain_stop, METH_VARARGS | METH_KEYWORDS, "Stops dbuting."},
    {"setDB", (PyCFunction)Gain_setDB, METH_O, "Sets gain factor in decibels."},
    {"setMul", (PyCFunction)Gain_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)Gain_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)Gain_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Gain_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/**********************************************************************
Number protocol struct. This allow to override the behaviour of mathematical
operations on the object. At the moment of the writing, only +, -, *and /,
and the corresponding "inplace" operations (a *= 1) are implemented. More
to comme in the future. Registered as "tp_as_number".
**********************************************************************/
/**************************************************************
Object's type declaration. The type's name should be "XXXType",
where XXX is replaced by the name of the object.
Fields not used by the object should simply be omitted from the slot table.
**************************************************************/
static PyType_Slot GainType_slots[] =
{
    {Py_tp_dealloc, Gain_dealloc},
    {Py_tp_doc, "Gain objects. Adjusts the gain of an input signal according to a value in decibels."},
    {Py_tp_traverse, Gain_traverse},
    {Py_tp_clear, Gain_clear},
    {Py_tp_methods, Gain_methods},
    {Py_tp_members, Gain_members},
    {Py_tp_getset, Gain_getset},
    {Py_nb_add, Gain_add},
    {Py_nb_subtract, Gain_sub},
    {Py_nb_multiply, Gain_multiply},
    {Py_nb_true_divide, Gain_div},
    {Py_nb_inplace_add, Gain_inplace_add},
    {Py_nb_inplace_subtract, Gain_inplace_sub},
    {Py_nb_inplace_multiply, Gain_inplace_multiply},
    {Py_nb_inplace_true_divide, Gain_inplace_div},
    {Py_tp_new, Gain_new},
    {0, NULL}
};

static PyType_Spec GainType_spec =
{
    "_pyo.Gain_base",
    sizeof(Gain),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    GainType_slots
};

PyTypeObject * PyoCreateGainType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &GainType_spec, NULL);
}
