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

#include "asigmodule.h"
#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "structmember.h"

#include <limits.h>

/* Convert native validation failures before changing retained sources or host RNG state. */
static int random_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError,"Invalid random generator configuration or stream connection.");
    }

    return -1;
}

/* Snapshot all candidate values before numeric conversions can reenter Python. */
static int random_choices(PyObject *arg, asig_sample **values, size_t *count)
{
    if (!PyList_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError,"Choice requires a nonempty list of numbers.");
        return -1;
    }

    PyObject *snapshot = PyList_AsTuple(arg);
    if (!snapshot)
    {
        return -1;
    }

    Py_ssize_t length = PyTuple_GET_SIZE(snapshot);
    if (length < 1 || length > INT_MAX || (size_t)length > SIZE_MAX/sizeof(asig_sample))
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError,"Invalid choice count.");
        return -1;
    }

    *values = PyMem_Malloc((size_t)length*sizeof(**values));
    if (!*values)
    {
        Py_DECREF(snapshot);
        PyErr_NoMemory();
        return -1;
    }

    for (Py_ssize_t i = 0; i < length; i++)
    {
        double value = PyFloat_AsDouble(PyTuple_GET_ITEM(snapshot,i));
        if (PyErr_Occurred())
        {
            PyMem_Free(*values);
            *values = NULL;
            Py_DECREF(snapshot);
            return -1;
        }

        (*values)[i] = (asig_sample)value;
    }

    Py_DECREF(snapshot);
    *count = (size_t)length;

    return 0;
}

/* Python parameter ownership and concrete native Randi state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter min;
    AsigParameter max;
    AsigParameter freq;
    asig_randi dsp;
} Randi;

static void Randi_compute(Randi *self)
{
    asig_randi_process(&self->dsp);
}

static int Randi_traverse(Randi *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->min.object);
    Py_VISIT(self->min.stream);
    Py_VISIT(self->max.object);
    Py_VISIT(self->max.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Randi_clear(Randi *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_randi_destroy(&self->dsp);
    Asig_ClearParameter(&self->min);
    Asig_ClearParameter(&self->max);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Randi_dealloc(Randi *self)
{
    pyo_GC_UNTRACK(self);
    Randi_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Randi_getServer(Randi *self)
{
    GET_SERVER
}

static PyObject *Randi_getStream(Randi *self)
{
    GET_STREAM
}

static PyObject *Randi_play(Randi *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *Randi_stop(Randi *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *Randi_setMul(Randi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Randi_setAdd(Randi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Randi_setDiv(Randi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Randi_setSub(Randi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Randi_multiply(Randi *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Randi_add(Randi *self, PyObject *arg)
{
    ADD
}

static PyObject *Randi_sub(Randi *self, PyObject *arg)
{
    SUB
}

static PyObject *Randi_div(Randi *self, PyObject *arg)
{
    DIV
}

static PyObject *Randi_inplace_multiply(Randi *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Randi_inplace_add(Randi *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Randi_inplace_sub(Randi *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Randi_inplace_div(Randi *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Randi_get_mul(Randi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Randi_set_mul(Randi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Randi_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Randi_get_add(Randi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Randi_set_add(Randi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Randi_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Randi_out(Randi *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Randi_apply_min(void *object, double value, const asig_stream *source)
{
    random_error(asig_randi_set_min(object,value,source));
}

static PyObject *Randi_setMin(Randi *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->min,Randi_apply_min,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Randi_get_min(Randi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->min,self->dsp.min);
}

static int Randi_set_min(Randi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Randi_setMin(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Randi_apply_max(void *object, double value, const asig_stream *source)
{
    random_error(asig_randi_set_max(object,value,source));
}

static PyObject *Randi_setMax(Randi *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->max,Randi_apply_max,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Randi_get_max(Randi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->max,self->dsp.max);
}

static int Randi_set_max(Randi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Randi_setMax(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Randi_apply_freq(void *object, double value, const asig_stream *source)
{
    random_error(asig_randi_set_freq(object,value,source));
}

static PyObject *Randi_setFreq(Randi *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->freq,Randi_apply_freq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Randi_get_freq(Randi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq,self->dsp.freq);
}

static int Randi_set_freq(Randi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Randi_setFreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Randi_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    PyObject *min = NULL;
    PyObject *max = NULL;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"min", "max", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|OOOOO",keywords,&min, &max, &freq, &mul, &add))
    {
        return NULL;
    }

    Randi *self = (Randi *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_randi_init_from_server(&self->dsp,&((Server *)self->server)->dsp, NULL, NULL);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (min)
    {
        PyObject *result = Randi_setMin(self,min);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (max)
    {
        PyObject *result = Randi_setMax(self,max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (freq)
    {
        PyObject *result = Randi_setFreq(self,freq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = Randi_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = Randi_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(Randi_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,RANDI_ID);
    asig_randi_set_random_state(&self->dsp,&state->rand_seed);
    asig_randi_reset(&self->dsp);

    return (PyObject *)self;
}

/* Checked native parameter properties for Randi. */
static PyGetSetDef Randi_getset[] = {
    {"mul",(getter)Randi_get_mul,(setter)Randi_set_mul,NULL,NULL},
    {"add",(getter)Randi_get_add,(setter)Randi_set_add,NULL,NULL},
    {"min",(getter)Randi_get_min,(setter)Randi_set_min,NULL,NULL},
    {"max",(getter)Randi_get_max,(setter)Randi_set_max,NULL,NULL},
    {"freq",(getter)Randi_get_freq,(setter)Randi_set_freq,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for Randi. */
static PyMemberDef Randi_members[] = {
    {"server",T_OBJECT_EX,offsetof(Randi,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(Randi,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for Randi. */
static PyMethodDef Randi_methods[] = {
    {"getServer",(PyCFunction)Randi_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)Randi_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)Randi_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)Randi_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)Randi_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)Randi_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)Randi_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)Randi_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)Randi_setDiv,METH_O,"setDiv."},
    {"setMin",(PyCFunction)Randi_setMin,METH_O,"setMin."},
    {"setMax",(PyCFunction)Randi_setMax,METH_O,"setMax."},
    {"setFreq",(PyCFunction)Randi_setFreq,METH_O,"setFreq."},
    {NULL}
};

/* Concrete Python heap-type protocol for Randi. */
static PyType_Slot RandiType_slots[] = {
    {Py_tp_dealloc,Randi_dealloc},
    {Py_tp_traverse,Randi_traverse},
    {Py_tp_clear,Randi_clear},
    {Py_tp_getset,Randi_getset},
    {Py_tp_members,Randi_members},
    {Py_tp_methods,Randi_methods},
    {Py_tp_new,Randi_new},
    {Py_nb_multiply,Randi_multiply},
    {Py_nb_add,Randi_add},
    {Py_nb_subtract,Randi_sub},
    {Py_nb_true_divide,Randi_div},
    {Py_nb_inplace_multiply,Randi_inplace_multiply},
    {Py_nb_inplace_add,Randi_inplace_add},
    {Py_nb_inplace_subtract,Randi_inplace_sub},
    {Py_nb_inplace_true_divide,Randi_inplace_div},
    {0,NULL}
};

/* Public base-object identity for Randi. */
static PyType_Spec RandiType_spec = {
    "_pyo.Randi_base",sizeof(Randi),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,RandiType_slots
};

PyTypeObject *PyoCreateRandiType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&RandiType_spec,NULL);
}

/* Python parameter ownership and concrete native Randh state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter min;
    AsigParameter max;
    AsigParameter freq;
    asig_randh dsp;
} Randh;

static void Randh_compute(Randh *self)
{
    asig_randh_process(&self->dsp);
}

static int Randh_traverse(Randh *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->min.object);
    Py_VISIT(self->min.stream);
    Py_VISIT(self->max.object);
    Py_VISIT(self->max.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Randh_clear(Randh *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_randh_destroy(&self->dsp);
    Asig_ClearParameter(&self->min);
    Asig_ClearParameter(&self->max);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Randh_dealloc(Randh *self)
{
    pyo_GC_UNTRACK(self);
    Randh_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Randh_getServer(Randh *self)
{
    GET_SERVER
}

static PyObject *Randh_getStream(Randh *self)
{
    GET_STREAM
}

static PyObject *Randh_play(Randh *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *Randh_stop(Randh *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *Randh_setMul(Randh *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Randh_setAdd(Randh *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Randh_setDiv(Randh *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Randh_setSub(Randh *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Randh_multiply(Randh *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Randh_add(Randh *self, PyObject *arg)
{
    ADD
}

static PyObject *Randh_sub(Randh *self, PyObject *arg)
{
    SUB
}

static PyObject *Randh_div(Randh *self, PyObject *arg)
{
    DIV
}

static PyObject *Randh_inplace_multiply(Randh *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Randh_inplace_add(Randh *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Randh_inplace_sub(Randh *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Randh_inplace_div(Randh *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Randh_get_mul(Randh *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Randh_set_mul(Randh *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Randh_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Randh_get_add(Randh *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Randh_set_add(Randh *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Randh_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Randh_out(Randh *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Randh_apply_min(void *object, double value, const asig_stream *source)
{
    random_error(asig_randh_set_min(object,value,source));
}

static PyObject *Randh_setMin(Randh *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->min,Randh_apply_min,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Randh_get_min(Randh *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->min,self->dsp.min);
}

static int Randh_set_min(Randh *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Randh_setMin(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Randh_apply_max(void *object, double value, const asig_stream *source)
{
    random_error(asig_randh_set_max(object,value,source));
}

static PyObject *Randh_setMax(Randh *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->max,Randh_apply_max,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Randh_get_max(Randh *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->max,self->dsp.max);
}

static int Randh_set_max(Randh *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Randh_setMax(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Randh_apply_freq(void *object, double value, const asig_stream *source)
{
    random_error(asig_randh_set_freq(object,value,source));
}

static PyObject *Randh_setFreq(Randh *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->freq,Randh_apply_freq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Randh_get_freq(Randh *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq,self->dsp.freq);
}

static int Randh_set_freq(Randh *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Randh_setFreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Randh_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    PyObject *min = NULL;
    PyObject *max = NULL;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"min", "max", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|OOOOO",keywords,&min, &max, &freq, &mul, &add))
    {
        return NULL;
    }

    Randh *self = (Randh *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_randh_init_from_server(&self->dsp,&((Server *)self->server)->dsp, NULL, NULL);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (min)
    {
        PyObject *result = Randh_setMin(self,min);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (max)
    {
        PyObject *result = Randh_setMax(self,max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (freq)
    {
        PyObject *result = Randh_setFreq(self,freq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = Randh_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = Randh_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(Randh_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,RANDH_ID);
    asig_randh_set_random_state(&self->dsp,&state->rand_seed);
    asig_randh_reset(&self->dsp);

    return (PyObject *)self;
}

/* Checked native parameter properties for Randh. */
static PyGetSetDef Randh_getset[] = {
    {"mul",(getter)Randh_get_mul,(setter)Randh_set_mul,NULL,NULL},
    {"add",(getter)Randh_get_add,(setter)Randh_set_add,NULL,NULL},
    {"min",(getter)Randh_get_min,(setter)Randh_set_min,NULL,NULL},
    {"max",(getter)Randh_get_max,(setter)Randh_set_max,NULL,NULL},
    {"freq",(getter)Randh_get_freq,(setter)Randh_set_freq,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for Randh. */
static PyMemberDef Randh_members[] = {
    {"server",T_OBJECT_EX,offsetof(Randh,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(Randh,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for Randh. */
static PyMethodDef Randh_methods[] = {
    {"getServer",(PyCFunction)Randh_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)Randh_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)Randh_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)Randh_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)Randh_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)Randh_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)Randh_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)Randh_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)Randh_setDiv,METH_O,"setDiv."},
    {"setMin",(PyCFunction)Randh_setMin,METH_O,"setMin."},
    {"setMax",(PyCFunction)Randh_setMax,METH_O,"setMax."},
    {"setFreq",(PyCFunction)Randh_setFreq,METH_O,"setFreq."},
    {NULL}
};

/* Concrete Python heap-type protocol for Randh. */
static PyType_Slot RandhType_slots[] = {
    {Py_tp_dealloc,Randh_dealloc},
    {Py_tp_traverse,Randh_traverse},
    {Py_tp_clear,Randh_clear},
    {Py_tp_getset,Randh_getset},
    {Py_tp_members,Randh_members},
    {Py_tp_methods,Randh_methods},
    {Py_tp_new,Randh_new},
    {Py_nb_multiply,Randh_multiply},
    {Py_nb_add,Randh_add},
    {Py_nb_subtract,Randh_sub},
    {Py_nb_true_divide,Randh_div},
    {Py_nb_inplace_multiply,Randh_inplace_multiply},
    {Py_nb_inplace_add,Randh_inplace_add},
    {Py_nb_inplace_subtract,Randh_inplace_sub},
    {Py_nb_inplace_true_divide,Randh_inplace_div},
    {0,NULL}
};

/* Public base-object identity for Randh. */
static PyType_Spec RandhType_spec = {
    "_pyo.Randh_base",sizeof(Randh),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,RandhType_slots
};

PyTypeObject *PyoCreateRandhType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&RandhType_spec,NULL);
}

/* Python parameter ownership and concrete native Choice state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    asig_choice dsp;
} Choice;

static void Choice_compute(Choice *self)
{
    asig_choice_process(&self->dsp);
}

static int Choice_traverse(Choice *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Choice_clear(Choice *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_choice_destroy(&self->dsp);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Choice_dealloc(Choice *self)
{
    pyo_GC_UNTRACK(self);
    Choice_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Choice_getServer(Choice *self)
{
    GET_SERVER
}

static PyObject *Choice_getStream(Choice *self)
{
    GET_STREAM
}

static PyObject *Choice_play(Choice *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *Choice_stop(Choice *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *Choice_setMul(Choice *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Choice_setAdd(Choice *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Choice_setDiv(Choice *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Choice_setSub(Choice *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Choice_multiply(Choice *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Choice_add(Choice *self, PyObject *arg)
{
    ADD
}

static PyObject *Choice_sub(Choice *self, PyObject *arg)
{
    SUB
}

static PyObject *Choice_div(Choice *self, PyObject *arg)
{
    DIV
}

static PyObject *Choice_inplace_multiply(Choice *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Choice_inplace_add(Choice *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Choice_inplace_sub(Choice *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Choice_inplace_div(Choice *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Choice_get_mul(Choice *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Choice_set_mul(Choice *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Choice_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Choice_get_add(Choice *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Choice_set_add(Choice *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Choice_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Choice_out(Choice *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Choice_apply_freq(void *object, double value, const asig_stream *source)
{
    random_error(asig_choice_set_freq(object,value,source));
}

static PyObject *Choice_setFreq(Choice *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->freq,Choice_apply_freq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Choice_get_freq(Choice *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq,self->dsp.freq);
}

static int Choice_set_freq(Choice *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Choice_setFreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Choice_setChoice(Choice *self, PyObject *arg)
{
    asig_sample *values = NULL;
    size_t count = 0;
    if (random_choices(arg,&values,&count) < 0)
    {
        return NULL;
    }

    asig_status status = asig_choice_set_choice(&self->dsp,values,count);
    PyMem_Free(values);
    if (random_error(status) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Choice_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    PyObject *choice = NULL;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"choice", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|OOO",keywords,&choice, &freq, &mul, &add))
    {
        return NULL;
    }

    asig_sample *values = NULL;
    size_t count = 0;
    if (random_choices(choice,&values,&count) < 0)
    {
        return NULL;
    }

    Choice *self = (Choice *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        PyMem_Free(values);
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        PyMem_Free(values);
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_choice_init_from_server(
        &self->dsp,
        &((Server *)self->server)->dsp,
        values,
        count,
        NULL,
        NULL
    );
    PyMem_Free(values);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (freq)
    {
        PyObject *result = Choice_setFreq(self,freq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = Choice_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = Choice_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(Choice_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,CHOICE_ID);
    asig_choice_set_random_state(&self->dsp,&state->rand_seed);
    asig_choice_reset(&self->dsp);

    return (PyObject *)self;
}

/* Checked native parameter properties for Choice. */
static PyGetSetDef Choice_getset[] = {
    {"mul",(getter)Choice_get_mul,(setter)Choice_set_mul,NULL,NULL},
    {"add",(getter)Choice_get_add,(setter)Choice_set_add,NULL,NULL},
    {"freq",(getter)Choice_get_freq,(setter)Choice_set_freq,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for Choice. */
static PyMemberDef Choice_members[] = {
    {"server",T_OBJECT_EX,offsetof(Choice,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(Choice,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for Choice. */
static PyMethodDef Choice_methods[] = {
    {"getServer",(PyCFunction)Choice_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)Choice_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)Choice_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)Choice_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)Choice_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)Choice_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)Choice_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)Choice_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)Choice_setDiv,METH_O,"setDiv."},
    {"setFreq",(PyCFunction)Choice_setFreq,METH_O,"setFreq."},
    {"setChoice",(PyCFunction)Choice_setChoice,METH_O,"setChoice."},
    {NULL}
};

/* Concrete Python heap-type protocol for Choice. */
static PyType_Slot ChoiceType_slots[] = {
    {Py_tp_dealloc,Choice_dealloc},
    {Py_tp_traverse,Choice_traverse},
    {Py_tp_clear,Choice_clear},
    {Py_tp_getset,Choice_getset},
    {Py_tp_members,Choice_members},
    {Py_tp_methods,Choice_methods},
    {Py_tp_new,Choice_new},
    {Py_nb_multiply,Choice_multiply},
    {Py_nb_add,Choice_add},
    {Py_nb_subtract,Choice_sub},
    {Py_nb_true_divide,Choice_div},
    {Py_nb_inplace_multiply,Choice_inplace_multiply},
    {Py_nb_inplace_add,Choice_inplace_add},
    {Py_nb_inplace_subtract,Choice_inplace_sub},
    {Py_nb_inplace_true_divide,Choice_inplace_div},
    {0,NULL}
};

/* Public base-object identity for Choice. */
static PyType_Spec ChoiceType_spec = {
    "_pyo.Choice_base",sizeof(Choice),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,ChoiceType_slots
};

PyTypeObject *PyoCreateChoiceType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&ChoiceType_spec,NULL);
}

/* Python parameter ownership and concrete native RandInt state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter max;
    AsigParameter freq;
    asig_rand_int dsp;
} RandInt;

static void RandInt_compute(RandInt *self)
{
    asig_rand_int_process(&self->dsp);
}

static int RandInt_traverse(RandInt *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->max.object);
    Py_VISIT(self->max.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int RandInt_clear(RandInt *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_rand_int_destroy(&self->dsp);
    Asig_ClearParameter(&self->max);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void RandInt_dealloc(RandInt *self)
{
    pyo_GC_UNTRACK(self);
    RandInt_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *RandInt_getServer(RandInt *self)
{
    GET_SERVER
}

static PyObject *RandInt_getStream(RandInt *self)
{
    GET_STREAM
}

static PyObject *RandInt_play(RandInt *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *RandInt_stop(RandInt *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *RandInt_setMul(RandInt *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *RandInt_setAdd(RandInt *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *RandInt_setDiv(RandInt *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *RandInt_setSub(RandInt *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *RandInt_multiply(RandInt *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *RandInt_add(RandInt *self, PyObject *arg)
{
    ADD
}

static PyObject *RandInt_sub(RandInt *self, PyObject *arg)
{
    SUB
}

static PyObject *RandInt_div(RandInt *self, PyObject *arg)
{
    DIV
}

static PyObject *RandInt_inplace_multiply(RandInt *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *RandInt_inplace_add(RandInt *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *RandInt_inplace_sub(RandInt *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *RandInt_inplace_div(RandInt *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *RandInt_get_mul(RandInt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int RandInt_set_mul(RandInt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = RandInt_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RandInt_get_add(RandInt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int RandInt_set_add(RandInt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = RandInt_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RandInt_out(RandInt *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void RandInt_apply_max(void *object, double value, const asig_stream *source)
{
    random_error(asig_rand_int_set_max(object,value,source));
}

static PyObject *RandInt_setMax(RandInt *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->max,RandInt_apply_max,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *RandInt_get_max(RandInt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->max,self->dsp.max);
}

static int RandInt_set_max(RandInt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = RandInt_setMax(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void RandInt_apply_freq(void *object, double value, const asig_stream *source)
{
    random_error(asig_rand_int_set_freq(object,value,source));
}

static PyObject *RandInt_setFreq(RandInt *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->freq,RandInt_apply_freq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *RandInt_get_freq(RandInt *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq,self->dsp.freq);
}

static int RandInt_set_freq(RandInt *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = RandInt_setFreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RandInt_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    PyObject *max = NULL;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"max", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|OOOO",keywords,&max, &freq, &mul, &add))
    {
        return NULL;
    }

    RandInt *self = (RandInt *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_rand_int_init_from_server(&self->dsp,&((Server *)self->server)->dsp, NULL, NULL);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (max)
    {
        PyObject *result = RandInt_setMax(self,max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (freq)
    {
        PyObject *result = RandInt_setFreq(self,freq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = RandInt_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = RandInt_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(RandInt_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,RANDINT_ID);
    asig_rand_int_set_random_state(&self->dsp,&state->rand_seed);
    asig_rand_int_reset(&self->dsp);

    return (PyObject *)self;
}

/* Checked native parameter properties for RandInt. */
static PyGetSetDef RandInt_getset[] = {
    {"mul",(getter)RandInt_get_mul,(setter)RandInt_set_mul,NULL,NULL},
    {"add",(getter)RandInt_get_add,(setter)RandInt_set_add,NULL,NULL},
    {"max",(getter)RandInt_get_max,(setter)RandInt_set_max,NULL,NULL},
    {"freq",(getter)RandInt_get_freq,(setter)RandInt_set_freq,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for RandInt. */
static PyMemberDef RandInt_members[] = {
    {"server",T_OBJECT_EX,offsetof(RandInt,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(RandInt,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for RandInt. */
static PyMethodDef RandInt_methods[] = {
    {"getServer",(PyCFunction)RandInt_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)RandInt_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)RandInt_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)RandInt_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)RandInt_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)RandInt_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)RandInt_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)RandInt_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)RandInt_setDiv,METH_O,"setDiv."},
    {"setMax",(PyCFunction)RandInt_setMax,METH_O,"setMax."},
    {"setFreq",(PyCFunction)RandInt_setFreq,METH_O,"setFreq."},
    {NULL}
};

/* Concrete Python heap-type protocol for RandInt. */
static PyType_Slot RandIntType_slots[] = {
    {Py_tp_dealloc,RandInt_dealloc},
    {Py_tp_traverse,RandInt_traverse},
    {Py_tp_clear,RandInt_clear},
    {Py_tp_getset,RandInt_getset},
    {Py_tp_members,RandInt_members},
    {Py_tp_methods,RandInt_methods},
    {Py_tp_new,RandInt_new},
    {Py_nb_multiply,RandInt_multiply},
    {Py_nb_add,RandInt_add},
    {Py_nb_subtract,RandInt_sub},
    {Py_nb_true_divide,RandInt_div},
    {Py_nb_inplace_multiply,RandInt_inplace_multiply},
    {Py_nb_inplace_add,RandInt_inplace_add},
    {Py_nb_inplace_subtract,RandInt_inplace_sub},
    {Py_nb_inplace_true_divide,RandInt_inplace_div},
    {0,NULL}
};

/* Public base-object identity for RandInt. */
static PyType_Spec RandIntType_spec = {
    "_pyo.RandInt_base",sizeof(RandInt),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,RandIntType_slots
};

PyTypeObject *PyoCreateRandIntType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&RandIntType_spec,NULL);
}

/* Python parameter ownership and concrete native RandDur state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter min;
    AsigParameter max;
    asig_rand_dur dsp;
} RandDur;

static void RandDur_compute(RandDur *self)
{
    asig_rand_dur_process(&self->dsp);
}

static int RandDur_traverse(RandDur *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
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

static int RandDur_clear(RandDur *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_rand_dur_destroy(&self->dsp);
    Asig_ClearParameter(&self->min);
    Asig_ClearParameter(&self->max);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void RandDur_dealloc(RandDur *self)
{
    pyo_GC_UNTRACK(self);
    RandDur_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *RandDur_getServer(RandDur *self)
{
    GET_SERVER
}

static PyObject *RandDur_getStream(RandDur *self)
{
    GET_STREAM
}

static PyObject *RandDur_play(RandDur *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *RandDur_stop(RandDur *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *RandDur_setMul(RandDur *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *RandDur_setAdd(RandDur *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *RandDur_setDiv(RandDur *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *RandDur_setSub(RandDur *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *RandDur_multiply(RandDur *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *RandDur_add(RandDur *self, PyObject *arg)
{
    ADD
}

static PyObject *RandDur_sub(RandDur *self, PyObject *arg)
{
    SUB
}

static PyObject *RandDur_div(RandDur *self, PyObject *arg)
{
    DIV
}

static PyObject *RandDur_inplace_multiply(RandDur *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *RandDur_inplace_add(RandDur *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *RandDur_inplace_sub(RandDur *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *RandDur_inplace_div(RandDur *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *RandDur_get_mul(RandDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int RandDur_set_mul(RandDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = RandDur_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RandDur_get_add(RandDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int RandDur_set_add(RandDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = RandDur_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RandDur_out(RandDur *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void RandDur_apply_min(void *object, double value, const asig_stream *source)
{
    random_error(asig_rand_dur_set_min(object,value,source));
}

static PyObject *RandDur_setMin(RandDur *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->min,RandDur_apply_min,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *RandDur_get_min(RandDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->min,self->dsp.min);
}

static int RandDur_set_min(RandDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = RandDur_setMin(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void RandDur_apply_max(void *object, double value, const asig_stream *source)
{
    random_error(asig_rand_dur_set_max(object,value,source));
}

static PyObject *RandDur_setMax(RandDur *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->max,RandDur_apply_max,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *RandDur_get_max(RandDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->max,self->dsp.max);
}

static int RandDur_set_max(RandDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = RandDur_setMax(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *RandDur_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    PyObject *min = NULL;
    PyObject *max = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"min", "max", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|OOOO",keywords,&min, &max, &mul, &add))
    {
        return NULL;
    }

    RandDur *self = (RandDur *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_rand_dur_init_from_server(&self->dsp,&((Server *)self->server)->dsp, NULL, NULL);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (min)
    {
        PyObject *result = RandDur_setMin(self,min);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (max)
    {
        PyObject *result = RandDur_setMax(self,max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = RandDur_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = RandDur_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(RandDur_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,RANDDUR_ID);
    asig_rand_dur_set_random_state(&self->dsp,&state->rand_seed);
    asig_rand_dur_reset(&self->dsp);

    return (PyObject *)self;
}

/* Checked native parameter properties for RandDur. */
static PyGetSetDef RandDur_getset[] = {
    {"mul",(getter)RandDur_get_mul,(setter)RandDur_set_mul,NULL,NULL},
    {"add",(getter)RandDur_get_add,(setter)RandDur_set_add,NULL,NULL},
    {"min",(getter)RandDur_get_min,(setter)RandDur_set_min,NULL,NULL},
    {"max",(getter)RandDur_get_max,(setter)RandDur_set_max,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for RandDur. */
static PyMemberDef RandDur_members[] = {
    {"server",T_OBJECT_EX,offsetof(RandDur,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(RandDur,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for RandDur. */
static PyMethodDef RandDur_methods[] = {
    {"getServer",(PyCFunction)RandDur_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)RandDur_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)RandDur_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)RandDur_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)RandDur_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)RandDur_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)RandDur_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)RandDur_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)RandDur_setDiv,METH_O,"setDiv."},
    {"setMin",(PyCFunction)RandDur_setMin,METH_O,"setMin."},
    {"setMax",(PyCFunction)RandDur_setMax,METH_O,"setMax."},
    {NULL}
};

/* Concrete Python heap-type protocol for RandDur. */
static PyType_Slot RandDurType_slots[] = {
    {Py_tp_dealloc,RandDur_dealloc},
    {Py_tp_traverse,RandDur_traverse},
    {Py_tp_clear,RandDur_clear},
    {Py_tp_getset,RandDur_getset},
    {Py_tp_members,RandDur_members},
    {Py_tp_methods,RandDur_methods},
    {Py_tp_new,RandDur_new},
    {Py_nb_multiply,RandDur_multiply},
    {Py_nb_add,RandDur_add},
    {Py_nb_subtract,RandDur_sub},
    {Py_nb_true_divide,RandDur_div},
    {Py_nb_inplace_multiply,RandDur_inplace_multiply},
    {Py_nb_inplace_add,RandDur_inplace_add},
    {Py_nb_inplace_subtract,RandDur_inplace_sub},
    {Py_nb_inplace_true_divide,RandDur_inplace_div},
    {0,NULL}
};

/* Public base-object identity for RandDur. */
static PyType_Spec RandDurType_spec = {
    "_pyo.RandDur_base",sizeof(RandDur),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,RandDurType_slots
};

PyTypeObject *PyoCreateRandDurType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&RandDurType_spec,NULL);
}

/* Python parameter ownership and concrete native Xnoise state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter x1;
    AsigParameter x2;
    AsigParameter freq;
    asig_xnoise dsp;
} Xnoise;

static void Xnoise_compute(Xnoise *self)
{
    asig_xnoise_process(&self->dsp);
}

static int Xnoise_traverse(Xnoise *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->x1.object);
    Py_VISIT(self->x1.stream);
    Py_VISIT(self->x2.object);
    Py_VISIT(self->x2.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Xnoise_clear(Xnoise *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_xnoise_destroy(&self->dsp);
    Asig_ClearParameter(&self->x1);
    Asig_ClearParameter(&self->x2);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Xnoise_dealloc(Xnoise *self)
{
    pyo_GC_UNTRACK(self);
    Xnoise_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Xnoise_getServer(Xnoise *self)
{
    GET_SERVER
}

static PyObject *Xnoise_getStream(Xnoise *self)
{
    GET_STREAM
}

static PyObject *Xnoise_play(Xnoise *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *Xnoise_stop(Xnoise *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *Xnoise_setMul(Xnoise *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Xnoise_setAdd(Xnoise *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Xnoise_setDiv(Xnoise *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Xnoise_setSub(Xnoise *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Xnoise_multiply(Xnoise *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Xnoise_add(Xnoise *self, PyObject *arg)
{
    ADD
}

static PyObject *Xnoise_sub(Xnoise *self, PyObject *arg)
{
    SUB
}

static PyObject *Xnoise_div(Xnoise *self, PyObject *arg)
{
    DIV
}

static PyObject *Xnoise_inplace_multiply(Xnoise *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Xnoise_inplace_add(Xnoise *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Xnoise_inplace_sub(Xnoise *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Xnoise_inplace_div(Xnoise *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Xnoise_get_mul(Xnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Xnoise_set_mul(Xnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Xnoise_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Xnoise_get_add(Xnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Xnoise_set_add(Xnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Xnoise_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Xnoise_out(Xnoise *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Xnoise_apply_x1(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_set_x1(object,value,source));
}

static PyObject *Xnoise_setX1(Xnoise *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->x1,Xnoise_apply_x1,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Xnoise_get_x1(Xnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x1,self->dsp.x1);
}

static int Xnoise_set_x1(Xnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Xnoise_setX1(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Xnoise_apply_x2(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_set_x2(object,value,source));
}

static PyObject *Xnoise_setX2(Xnoise *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->x2,Xnoise_apply_x2,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Xnoise_get_x2(Xnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x2,self->dsp.x2);
}

static int Xnoise_set_x2(Xnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Xnoise_setX2(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Xnoise_apply_freq(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_set_freq(object,value,source));
}

static PyObject *Xnoise_setFreq(Xnoise *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->freq,Xnoise_apply_freq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Xnoise_get_freq(Xnoise *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq,self->dsp.freq);
}

static int Xnoise_set_freq(Xnoise *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Xnoise_setFreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Xnoise_setType(Xnoise *self, PyObject *arg)
{
    long type = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (type < 0 || type > 12)
    {
        PyErr_SetString(PyExc_ValueError,"Distribution must be in [0,12].");
        return NULL;
    }

    if (random_error(asig_xnoise_set_type(&self->dsp,(int)type)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Xnoise_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    int type = 0;
    PyObject *freq = NULL;
    PyObject *x1 = NULL;
    PyObject *x2 = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"type", "freq", "x1", "x2", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|iOOOOO",keywords,&type, &freq, &x1, &x2, &mul, &add))
    {
        return NULL;
    }

    if (type < 0 || type > 12)
    {
        PyErr_SetString(PyExc_ValueError,"Distribution must be in [0,12].");
        return NULL;
    }

    Xnoise *self = (Xnoise *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_xnoise_init_from_server(&self->dsp,&((Server *)self->server)->dsp, NULL, NULL);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (x1)
    {
        PyObject *result = Xnoise_setX1(self,x1);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (x2)
    {
        PyObject *result = Xnoise_setX2(self,x2);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (freq)
    {
        PyObject *result = Xnoise_setFreq(self,freq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = Xnoise_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = Xnoise_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    asig_xnoise_set_type(&self->dsp,type);
    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(Xnoise_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,XNOISE_ID);
    asig_xnoise_set_random_state(&self->dsp,&state->rand_seed);
    asig_xnoise_reset(&self->dsp);

    return (PyObject *)self;
}

/* Checked native parameter properties for Xnoise. */
static PyGetSetDef Xnoise_getset[] = {
    {"mul",(getter)Xnoise_get_mul,(setter)Xnoise_set_mul,NULL,NULL},
    {"add",(getter)Xnoise_get_add,(setter)Xnoise_set_add,NULL,NULL},
    {"x1",(getter)Xnoise_get_x1,(setter)Xnoise_set_x1,NULL,NULL},
    {"x2",(getter)Xnoise_get_x2,(setter)Xnoise_set_x2,NULL,NULL},
    {"freq",(getter)Xnoise_get_freq,(setter)Xnoise_set_freq,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for Xnoise. */
static PyMemberDef Xnoise_members[] = {
    {"server",T_OBJECT_EX,offsetof(Xnoise,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(Xnoise,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for Xnoise. */
static PyMethodDef Xnoise_methods[] = {
    {"getServer",(PyCFunction)Xnoise_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)Xnoise_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)Xnoise_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)Xnoise_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)Xnoise_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)Xnoise_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)Xnoise_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)Xnoise_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)Xnoise_setDiv,METH_O,"setDiv."},
    {"setX1",(PyCFunction)Xnoise_setX1,METH_O,"setX1."},
    {"setX2",(PyCFunction)Xnoise_setX2,METH_O,"setX2."},
    {"setFreq",(PyCFunction)Xnoise_setFreq,METH_O,"setFreq."},
    {"setType",(PyCFunction)Xnoise_setType,METH_O,"setType."},
    {NULL}
};

/* Concrete Python heap-type protocol for Xnoise. */
static PyType_Slot XnoiseType_slots[] = {
    {Py_tp_dealloc,Xnoise_dealloc},
    {Py_tp_traverse,Xnoise_traverse},
    {Py_tp_clear,Xnoise_clear},
    {Py_tp_getset,Xnoise_getset},
    {Py_tp_members,Xnoise_members},
    {Py_tp_methods,Xnoise_methods},
    {Py_tp_new,Xnoise_new},
    {Py_nb_multiply,Xnoise_multiply},
    {Py_nb_add,Xnoise_add},
    {Py_nb_subtract,Xnoise_sub},
    {Py_nb_true_divide,Xnoise_div},
    {Py_nb_inplace_multiply,Xnoise_inplace_multiply},
    {Py_nb_inplace_add,Xnoise_inplace_add},
    {Py_nb_inplace_subtract,Xnoise_inplace_sub},
    {Py_nb_inplace_true_divide,Xnoise_inplace_div},
    {0,NULL}
};

/* Public base-object identity for Xnoise. */
static PyType_Spec XnoiseType_spec = {
    "_pyo.Xnoise_base",sizeof(Xnoise),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,XnoiseType_slots
};

PyTypeObject *PyoCreateXnoiseType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&XnoiseType_spec,NULL);
}

/* Python parameter ownership and concrete native XnoiseMidi state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter x1;
    AsigParameter x2;
    AsigParameter freq;
    asig_xnoise_midi dsp;
} XnoiseMidi;

static void XnoiseMidi_compute(XnoiseMidi *self)
{
    asig_xnoise_midi_process(&self->dsp);
}

static int XnoiseMidi_traverse(XnoiseMidi *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->x1.object);
    Py_VISIT(self->x1.stream);
    Py_VISIT(self->x2.object);
    Py_VISIT(self->x2.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int XnoiseMidi_clear(XnoiseMidi *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_xnoise_midi_destroy(&self->dsp);
    Asig_ClearParameter(&self->x1);
    Asig_ClearParameter(&self->x2);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void XnoiseMidi_dealloc(XnoiseMidi *self)
{
    pyo_GC_UNTRACK(self);
    XnoiseMidi_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *XnoiseMidi_getServer(XnoiseMidi *self)
{
    GET_SERVER
}

static PyObject *XnoiseMidi_getStream(XnoiseMidi *self)
{
    GET_STREAM
}

static PyObject *XnoiseMidi_play(XnoiseMidi *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *XnoiseMidi_stop(XnoiseMidi *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *XnoiseMidi_setMul(XnoiseMidi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *XnoiseMidi_setAdd(XnoiseMidi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *XnoiseMidi_setDiv(XnoiseMidi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *XnoiseMidi_setSub(XnoiseMidi *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *XnoiseMidi_multiply(XnoiseMidi *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *XnoiseMidi_add(XnoiseMidi *self, PyObject *arg)
{
    ADD
}

static PyObject *XnoiseMidi_sub(XnoiseMidi *self, PyObject *arg)
{
    SUB
}

static PyObject *XnoiseMidi_div(XnoiseMidi *self, PyObject *arg)
{
    DIV
}

static PyObject *XnoiseMidi_inplace_multiply(XnoiseMidi *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *XnoiseMidi_inplace_add(XnoiseMidi *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *XnoiseMidi_inplace_sub(XnoiseMidi *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *XnoiseMidi_inplace_div(XnoiseMidi *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *XnoiseMidi_get_mul(XnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int XnoiseMidi_set_mul(XnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = XnoiseMidi_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *XnoiseMidi_get_add(XnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int XnoiseMidi_set_add(XnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = XnoiseMidi_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *XnoiseMidi_out(XnoiseMidi *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void XnoiseMidi_apply_x1(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_midi_set_x1(object,value,source));
}

static PyObject *XnoiseMidi_setX1(XnoiseMidi *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->x1,XnoiseMidi_apply_x1,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *XnoiseMidi_get_x1(XnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x1,self->dsp.x1);
}

static int XnoiseMidi_set_x1(XnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = XnoiseMidi_setX1(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void XnoiseMidi_apply_x2(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_midi_set_x2(object,value,source));
}

static PyObject *XnoiseMidi_setX2(XnoiseMidi *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->x2,XnoiseMidi_apply_x2,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *XnoiseMidi_get_x2(XnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x2,self->dsp.x2);
}

static int XnoiseMidi_set_x2(XnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = XnoiseMidi_setX2(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void XnoiseMidi_apply_freq(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_midi_set_freq(object,value,source));
}

static PyObject *XnoiseMidi_setFreq(XnoiseMidi *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->freq,XnoiseMidi_apply_freq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *XnoiseMidi_get_freq(XnoiseMidi *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq,self->dsp.freq);
}

static int XnoiseMidi_set_freq(XnoiseMidi *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = XnoiseMidi_setFreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *XnoiseMidi_setType(XnoiseMidi *self, PyObject *arg)
{
    long type = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (type < 0 || type > 12)
    {
        PyErr_SetString(PyExc_ValueError,"Distribution must be in [0,12].");
        return NULL;
    }

    if (random_error(asig_xnoise_midi_set_type(&self->dsp,(int)type)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *XnoiseMidi_setScale(XnoiseMidi *self, PyObject *arg)
{
    long scale = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (scale < 0 || scale > 2)
    {
        PyErr_SetString(PyExc_ValueError,"Scale must be in [0,2].");
        return NULL;
    }

    if (random_error(asig_xnoise_midi_set_scale(&self->dsp,(int)scale)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *XnoiseMidi_setRange(XnoiseMidi *self, PyObject *args)
{
    int minimum, maximum;
    if (!PyArg_ParseTuple(args,"ii",&minimum,&maximum))
    {
        return NULL;
    }

    if (random_error(asig_xnoise_midi_set_range(&self->dsp,minimum,maximum)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *XnoiseMidi_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    int type = 0;
    PyObject *freq = NULL;
    PyObject *x1 = NULL;
    PyObject *x2 = NULL;
    int scale = 0;
    PyObject *range = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"type", "freq", "x1", "x2", "scale", "range", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|iOOOiOOO",keywords,&type, &freq, &x1, &x2, &scale, &range, &mul, &add))
    {
        return NULL;
    }

    if (type < 0 || type > 12)
    {
        PyErr_SetString(PyExc_ValueError,"Distribution must be in [0,12].");
        return NULL;
    }

    if (scale < 0 || scale > 2)
    {
        PyErr_SetString(PyExc_ValueError,"Scale must be in [0,2].");
        return NULL;
    }

    XnoiseMidi *self = (XnoiseMidi *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_xnoise_midi_init_from_server(&self->dsp,&((Server *)self->server)->dsp, NULL, NULL);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (x1)
    {
        PyObject *result = XnoiseMidi_setX1(self,x1);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (x2)
    {
        PyObject *result = XnoiseMidi_setX2(self,x2);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (freq)
    {
        PyObject *result = XnoiseMidi_setFreq(self,freq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = XnoiseMidi_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = XnoiseMidi_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    asig_xnoise_midi_set_type(&self->dsp,type);
    asig_xnoise_midi_set_scale(&self->dsp,scale);
    if (range)
    {
        PyObject *result = XnoiseMidi_setRange(self,range);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(XnoiseMidi_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,XNOISEMIDI_ID);
    asig_xnoise_midi_set_random_state(&self->dsp,&state->rand_seed);
    asig_xnoise_midi_reset(&self->dsp);

    return (PyObject *)self;
}

/* Checked native parameter properties for XnoiseMidi. */
static PyGetSetDef XnoiseMidi_getset[] = {
    {"mul",(getter)XnoiseMidi_get_mul,(setter)XnoiseMidi_set_mul,NULL,NULL},
    {"add",(getter)XnoiseMidi_get_add,(setter)XnoiseMidi_set_add,NULL,NULL},
    {"x1",(getter)XnoiseMidi_get_x1,(setter)XnoiseMidi_set_x1,NULL,NULL},
    {"x2",(getter)XnoiseMidi_get_x2,(setter)XnoiseMidi_set_x2,NULL,NULL},
    {"freq",(getter)XnoiseMidi_get_freq,(setter)XnoiseMidi_set_freq,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for XnoiseMidi. */
static PyMemberDef XnoiseMidi_members[] = {
    {"server",T_OBJECT_EX,offsetof(XnoiseMidi,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(XnoiseMidi,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for XnoiseMidi. */
static PyMethodDef XnoiseMidi_methods[] = {
    {"getServer",(PyCFunction)XnoiseMidi_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)XnoiseMidi_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)XnoiseMidi_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)XnoiseMidi_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)XnoiseMidi_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)XnoiseMidi_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)XnoiseMidi_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)XnoiseMidi_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)XnoiseMidi_setDiv,METH_O,"setDiv."},
    {"setX1",(PyCFunction)XnoiseMidi_setX1,METH_O,"setX1."},
    {"setX2",(PyCFunction)XnoiseMidi_setX2,METH_O,"setX2."},
    {"setFreq",(PyCFunction)XnoiseMidi_setFreq,METH_O,"setFreq."},
    {"setType",(PyCFunction)XnoiseMidi_setType,METH_O,"setType."},
    {"setScale",(PyCFunction)XnoiseMidi_setScale,METH_O,"setScale."},
    {"setRange",(PyCFunction)XnoiseMidi_setRange,METH_VARARGS,"setRange."},
    {NULL}
};

/* Concrete Python heap-type protocol for XnoiseMidi. */
static PyType_Slot XnoiseMidiType_slots[] = {
    {Py_tp_dealloc,XnoiseMidi_dealloc},
    {Py_tp_traverse,XnoiseMidi_traverse},
    {Py_tp_clear,XnoiseMidi_clear},
    {Py_tp_getset,XnoiseMidi_getset},
    {Py_tp_members,XnoiseMidi_members},
    {Py_tp_methods,XnoiseMidi_methods},
    {Py_tp_new,XnoiseMidi_new},
    {Py_nb_multiply,XnoiseMidi_multiply},
    {Py_nb_add,XnoiseMidi_add},
    {Py_nb_subtract,XnoiseMidi_sub},
    {Py_nb_true_divide,XnoiseMidi_div},
    {Py_nb_inplace_multiply,XnoiseMidi_inplace_multiply},
    {Py_nb_inplace_add,XnoiseMidi_inplace_add},
    {Py_nb_inplace_subtract,XnoiseMidi_inplace_sub},
    {Py_nb_inplace_true_divide,XnoiseMidi_inplace_div},
    {0,NULL}
};

/* Public base-object identity for XnoiseMidi. */
static PyType_Spec XnoiseMidiType_spec = {
    "_pyo.XnoiseMidi_base",sizeof(XnoiseMidi),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,XnoiseMidiType_slots
};

PyTypeObject *PyoCreateXnoiseMidiType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&XnoiseMidiType_spec,NULL);
}

/* Python parameter ownership and concrete native XnoiseDur state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter x1;
    AsigParameter x2;
    AsigParameter min;
    AsigParameter max;
    asig_xnoise_dur dsp;
} XnoiseDur;

static void XnoiseDur_compute(XnoiseDur *self)
{
    asig_xnoise_dur_process(&self->dsp);
}

static int XnoiseDur_traverse(XnoiseDur *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->x1.object);
    Py_VISIT(self->x1.stream);
    Py_VISIT(self->x2.object);
    Py_VISIT(self->x2.stream);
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

static int XnoiseDur_clear(XnoiseDur *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_xnoise_dur_destroy(&self->dsp);
    Asig_ClearParameter(&self->x1);
    Asig_ClearParameter(&self->x2);
    Asig_ClearParameter(&self->min);
    Asig_ClearParameter(&self->max);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void XnoiseDur_dealloc(XnoiseDur *self)
{
    pyo_GC_UNTRACK(self);
    XnoiseDur_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *XnoiseDur_getServer(XnoiseDur *self)
{
    GET_SERVER
}

static PyObject *XnoiseDur_getStream(XnoiseDur *self)
{
    GET_STREAM
}

static PyObject *XnoiseDur_play(XnoiseDur *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *XnoiseDur_stop(XnoiseDur *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *XnoiseDur_setMul(XnoiseDur *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *XnoiseDur_setAdd(XnoiseDur *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *XnoiseDur_setDiv(XnoiseDur *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *XnoiseDur_setSub(XnoiseDur *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *XnoiseDur_multiply(XnoiseDur *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *XnoiseDur_add(XnoiseDur *self, PyObject *arg)
{
    ADD
}

static PyObject *XnoiseDur_sub(XnoiseDur *self, PyObject *arg)
{
    SUB
}

static PyObject *XnoiseDur_div(XnoiseDur *self, PyObject *arg)
{
    DIV
}

static PyObject *XnoiseDur_inplace_multiply(XnoiseDur *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *XnoiseDur_inplace_add(XnoiseDur *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *XnoiseDur_inplace_sub(XnoiseDur *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *XnoiseDur_inplace_div(XnoiseDur *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *XnoiseDur_get_mul(XnoiseDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int XnoiseDur_set_mul(XnoiseDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = XnoiseDur_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *XnoiseDur_get_add(XnoiseDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int XnoiseDur_set_add(XnoiseDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = XnoiseDur_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *XnoiseDur_out(XnoiseDur *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void XnoiseDur_apply_x1(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_dur_set_x1(object,value,source));
}

static PyObject *XnoiseDur_setX1(XnoiseDur *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->x1,XnoiseDur_apply_x1,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *XnoiseDur_get_x1(XnoiseDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x1,self->dsp.x1);
}

static int XnoiseDur_set_x1(XnoiseDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = XnoiseDur_setX1(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void XnoiseDur_apply_x2(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_dur_set_x2(object,value,source));
}

static PyObject *XnoiseDur_setX2(XnoiseDur *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->x2,XnoiseDur_apply_x2,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *XnoiseDur_get_x2(XnoiseDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->x2,self->dsp.x2);
}

static int XnoiseDur_set_x2(XnoiseDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = XnoiseDur_setX2(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void XnoiseDur_apply_min(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_dur_set_min(object,value,source));
}

static PyObject *XnoiseDur_setMin(XnoiseDur *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->min,XnoiseDur_apply_min,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *XnoiseDur_get_min(XnoiseDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->min,self->dsp.min);
}

static int XnoiseDur_set_min(XnoiseDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = XnoiseDur_setMin(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void XnoiseDur_apply_max(void *object, double value, const asig_stream *source)
{
    random_error(asig_xnoise_dur_set_max(object,value,source));
}

static PyObject *XnoiseDur_setMax(XnoiseDur *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->max,XnoiseDur_apply_max,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *XnoiseDur_get_max(XnoiseDur *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->max,self->dsp.max);
}

static int XnoiseDur_set_max(XnoiseDur *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = XnoiseDur_setMax(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *XnoiseDur_setType(XnoiseDur *self, PyObject *arg)
{
    long type = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (type < 0 || type > 12)
    {
        PyErr_SetString(PyExc_ValueError,"Distribution must be in [0,12].");
        return NULL;
    }

    if (random_error(asig_xnoise_dur_set_type(&self->dsp,(int)type)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *XnoiseDur_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    int type = 0;
    PyObject *min = NULL;
    PyObject *max = NULL;
    PyObject *x1 = NULL;
    PyObject *x2 = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"type", "min", "max", "x1", "x2", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|iOOOOOO",keywords,&type, &min, &max, &x1, &x2, &mul, &add))
    {
        return NULL;
    }

    if (type < 0 || type > 12)
    {
        PyErr_SetString(PyExc_ValueError,"Distribution must be in [0,12].");
        return NULL;
    }

    XnoiseDur *self = (XnoiseDur *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_xnoise_dur_init_from_server(&self->dsp,&((Server *)self->server)->dsp, NULL, NULL);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (x1)
    {
        PyObject *result = XnoiseDur_setX1(self,x1);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (x2)
    {
        PyObject *result = XnoiseDur_setX2(self,x2);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (min)
    {
        PyObject *result = XnoiseDur_setMin(self,min);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (max)
    {
        PyObject *result = XnoiseDur_setMax(self,max);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = XnoiseDur_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = XnoiseDur_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    asig_xnoise_dur_set_type(&self->dsp,type);
    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(XnoiseDur_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,XNOISEDUR_ID);
    asig_xnoise_dur_set_random_state(&self->dsp,&state->rand_seed);
    asig_xnoise_dur_reset(&self->dsp);

    return (PyObject *)self;
}

/* Checked native parameter properties for XnoiseDur. */
static PyGetSetDef XnoiseDur_getset[] = {
    {"mul",(getter)XnoiseDur_get_mul,(setter)XnoiseDur_set_mul,NULL,NULL},
    {"add",(getter)XnoiseDur_get_add,(setter)XnoiseDur_set_add,NULL,NULL},
    {"x1",(getter)XnoiseDur_get_x1,(setter)XnoiseDur_set_x1,NULL,NULL},
    {"x2",(getter)XnoiseDur_get_x2,(setter)XnoiseDur_set_x2,NULL,NULL},
    {"min",(getter)XnoiseDur_get_min,(setter)XnoiseDur_set_min,NULL,NULL},
    {"max",(getter)XnoiseDur_get_max,(setter)XnoiseDur_set_max,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for XnoiseDur. */
static PyMemberDef XnoiseDur_members[] = {
    {"server",T_OBJECT_EX,offsetof(XnoiseDur,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(XnoiseDur,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for XnoiseDur. */
static PyMethodDef XnoiseDur_methods[] = {
    {"getServer",(PyCFunction)XnoiseDur_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)XnoiseDur_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)XnoiseDur_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)XnoiseDur_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)XnoiseDur_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)XnoiseDur_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)XnoiseDur_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)XnoiseDur_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)XnoiseDur_setDiv,METH_O,"setDiv."},
    {"setX1",(PyCFunction)XnoiseDur_setX1,METH_O,"setX1."},
    {"setX2",(PyCFunction)XnoiseDur_setX2,METH_O,"setX2."},
    {"setMin",(PyCFunction)XnoiseDur_setMin,METH_O,"setMin."},
    {"setMax",(PyCFunction)XnoiseDur_setMax,METH_O,"setMax."},
    {"setType",(PyCFunction)XnoiseDur_setType,METH_O,"setType."},
    {NULL}
};

/* Concrete Python heap-type protocol for XnoiseDur. */
static PyType_Slot XnoiseDurType_slots[] = {
    {Py_tp_dealloc,XnoiseDur_dealloc},
    {Py_tp_traverse,XnoiseDur_traverse},
    {Py_tp_clear,XnoiseDur_clear},
    {Py_tp_getset,XnoiseDur_getset},
    {Py_tp_members,XnoiseDur_members},
    {Py_tp_methods,XnoiseDur_methods},
    {Py_tp_new,XnoiseDur_new},
    {Py_nb_multiply,XnoiseDur_multiply},
    {Py_nb_add,XnoiseDur_add},
    {Py_nb_subtract,XnoiseDur_sub},
    {Py_nb_true_divide,XnoiseDur_div},
    {Py_nb_inplace_multiply,XnoiseDur_inplace_multiply},
    {Py_nb_inplace_add,XnoiseDur_inplace_add},
    {Py_nb_inplace_subtract,XnoiseDur_inplace_sub},
    {Py_nb_inplace_true_divide,XnoiseDur_inplace_div},
    {0,NULL}
};

/* Public base-object identity for XnoiseDur. */
static PyType_Spec XnoiseDurType_spec = {
    "_pyo.XnoiseDur_base",sizeof(XnoiseDur),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,XnoiseDurType_slots
};

PyTypeObject *PyoCreateXnoiseDurType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&XnoiseDurType_spec,NULL);
}

/* Python parameter ownership and concrete native Urn state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter freq;
    TriggerStream *trig_stream;
    asig_urn dsp;
} Urn;

static void Urn_compute(Urn *self)
{
    asig_urn_process(&self->dsp);
}

static int Urn_traverse(Urn *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->trig_stream);

    return 0;
}

static int Urn_clear(Urn *self)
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
    }

    asig_urn_destroy(&self->dsp);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->trig_stream);
    Py_CLEAR(self->server);

    return 0;
}

static void Urn_dealloc(Urn *self)
{
    pyo_GC_UNTRACK(self);
    Urn_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Urn_getServer(Urn *self)
{
    GET_SERVER
}

static PyObject *Urn_getStream(Urn *self)
{
    GET_STREAM
}

static PyObject *Urn_play(Urn *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *Urn_stop(Urn *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *Urn_setMul(Urn *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Urn_setAdd(Urn *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Urn_setDiv(Urn *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Urn_setSub(Urn *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Urn_multiply(Urn *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Urn_add(Urn *self, PyObject *arg)
{
    ADD
}

static PyObject *Urn_sub(Urn *self, PyObject *arg)
{
    SUB
}

static PyObject *Urn_div(Urn *self, PyObject *arg)
{
    DIV
}

static PyObject *Urn_inplace_multiply(Urn *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Urn_inplace_add(Urn *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Urn_inplace_sub(Urn *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Urn_inplace_div(Urn *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Urn_get_mul(Urn *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Urn_set_mul(Urn *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Urn_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Urn_get_add(Urn *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Urn_set_add(Urn *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Urn_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Urn_out(Urn *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void Urn_apply_freq(void *object, double value, const asig_stream *source)
{
    random_error(asig_urn_set_freq(object,value,source));
}

static PyObject *Urn_setFreq(Urn *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->freq,Urn_apply_freq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Urn_get_freq(Urn *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq,self->dsp.freq);
}

static int Urn_set_freq(Urn *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = Urn_setFreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Urn_setMax(Urn *self, PyObject *arg)
{
    long maximum = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (maximum < INT_MIN || maximum > INT_MAX)
    {
        PyErr_SetString(PyExc_OverflowError,"Urn pool exceeds int range.");
        return NULL;
    }

    if (random_error(asig_urn_set_max(&self->dsp,(int)maximum)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Urn_getTriggerStream(Urn *self)
{
    if (!self->trig_stream)
    {
        PyErr_SetString(PyExc_RuntimeError,"Trigger stream is unavailable.");
        return NULL;
    }

    if (!self->trig_stream->owner)
    {
        self->trig_stream->owner = Py_NewRef(self);
    }

    return Py_NewRef(self->trig_stream);
}

static PyObject *Urn_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    int max = 100;
    PyObject *freq = NULL;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"max", "freq", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|iOOO",keywords,&max, &freq, &mul, &add))
    {
        return NULL;
    }

    Urn *self = (Urn *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_urn_init_from_server(&self->dsp,&((Server *)self->server)->dsp, max, NULL, NULL);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (freq)
    {
        PyObject *result = Urn_setFreq(self,freq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = Urn_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = Urn_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    self->trig_stream = (TriggerStream *)PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM)->tp_alloc(
        PyoType_GetCurrent(PYO_RUNTIME_TYPE_TRIGGER_STREAM),0);
    if (!self->trig_stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->trig_stream->data = self->dsp.trigs_buffer;
    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(Urn_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    PyoModuleState *state = PyoState_Get();
    if (!state)
    {
        Py_DECREF(self);
        return NULL;
    }

    Server_generateSeed((Server *)self->server,URN_ID);
    asig_urn_set_random_state(&self->dsp,&state->rand_seed);
    asig_urn_reset(&self->dsp);

    return (PyObject *)self;
}

/* Checked native parameter properties for Urn. */
static PyGetSetDef Urn_getset[] = {
    {"mul",(getter)Urn_get_mul,(setter)Urn_set_mul,NULL,NULL},
    {"add",(getter)Urn_get_add,(setter)Urn_set_add,NULL,NULL},
    {"freq",(getter)Urn_get_freq,(setter)Urn_set_freq,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for Urn. */
static PyMemberDef Urn_members[] = {
    {"server",T_OBJECT_EX,offsetof(Urn,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(Urn,stream),READONLY,"stream."},
    {"trig_stream",T_OBJECT_EX,offsetof(Urn,trig_stream),READONLY,"trig_stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for Urn. */
static PyMethodDef Urn_methods[] = {
    {"getServer",(PyCFunction)Urn_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)Urn_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)Urn_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)Urn_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)Urn_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)Urn_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)Urn_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)Urn_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)Urn_setDiv,METH_O,"setDiv."},
    {"setFreq",(PyCFunction)Urn_setFreq,METH_O,"setFreq."},
    {"setMax",(PyCFunction)Urn_setMax,METH_O,"setMax."},
    {"_getTriggerStream",(PyCFunction)Urn_getTriggerStream,METH_NOARGS,"_getTriggerStream."},
    {NULL}
};

/* Concrete Python heap-type protocol for Urn. */
static PyType_Slot UrnType_slots[] = {
    {Py_tp_dealloc,Urn_dealloc},
    {Py_tp_traverse,Urn_traverse},
    {Py_tp_clear,Urn_clear},
    {Py_tp_getset,Urn_getset},
    {Py_tp_members,Urn_members},
    {Py_tp_methods,Urn_methods},
    {Py_tp_new,Urn_new},
    {Py_nb_multiply,Urn_multiply},
    {Py_nb_add,Urn_add},
    {Py_nb_subtract,Urn_sub},
    {Py_nb_true_divide,Urn_div},
    {Py_nb_inplace_multiply,Urn_inplace_multiply},
    {Py_nb_inplace_add,Urn_inplace_add},
    {Py_nb_inplace_subtract,Urn_inplace_sub},
    {Py_nb_inplace_true_divide,Urn_inplace_div},
    {0,NULL}
};

/* Public base-object identity for Urn. */
static PyType_Spec UrnType_spec = {
    "_pyo.Urn_base",sizeof(Urn),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,UrnType_slots
};

PyTypeObject *PyoCreateUrnType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&UrnType_spec,NULL);
}

/* Python parameter ownership and concrete native LogiMap state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter chaos;
    AsigParameter freq;
    asig_logi_map dsp;
} LogiMap;

static void LogiMap_compute(LogiMap *self)
{
    asig_logi_map_process(&self->dsp);
}

static int LogiMap_traverse(LogiMap *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->chaos.object);
    Py_VISIT(self->chaos.stream);
    Py_VISIT(self->freq.object);
    Py_VISIT(self->freq.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int LogiMap_clear(LogiMap *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_logi_map_destroy(&self->dsp);
    Asig_ClearParameter(&self->chaos);
    Asig_ClearParameter(&self->freq);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void LogiMap_dealloc(LogiMap *self)
{
    pyo_GC_UNTRACK(self);
    LogiMap_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *LogiMap_getServer(LogiMap *self)
{
    GET_SERVER
}

static PyObject *LogiMap_getStream(LogiMap *self)
{
    GET_STREAM
}

static PyObject *LogiMap_play(LogiMap *self, PyObject *args, PyObject *kwds)
{
    PyObject *result = Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
    if (result)
    {
        asig_logi_map_reset(&self->dsp);
    }

    return result;
}

static PyObject *LogiMap_stop(LogiMap *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *LogiMap_setMul(LogiMap *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *LogiMap_setAdd(LogiMap *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *LogiMap_setDiv(LogiMap *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *LogiMap_setSub(LogiMap *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *LogiMap_multiply(LogiMap *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *LogiMap_add(LogiMap *self, PyObject *arg)
{
    ADD
}

static PyObject *LogiMap_sub(LogiMap *self, PyObject *arg)
{
    SUB
}

static PyObject *LogiMap_div(LogiMap *self, PyObject *arg)
{
    DIV
}

static PyObject *LogiMap_inplace_multiply(LogiMap *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *LogiMap_inplace_add(LogiMap *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *LogiMap_inplace_sub(LogiMap *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *LogiMap_inplace_div(LogiMap *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *LogiMap_get_mul(LogiMap *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int LogiMap_set_mul(LogiMap *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = LogiMap_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *LogiMap_get_add(LogiMap *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int LogiMap_set_add(LogiMap *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = LogiMap_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *LogiMap_out(LogiMap *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self, self->server, &self->dsp.base, args, kwds, 1);
}

static void LogiMap_apply_chaos(void *object, double value, const asig_stream *source)
{
    random_error(asig_logi_map_set_chaos(object,value,source));
}

static PyObject *LogiMap_setChaos(LogiMap *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->chaos,LogiMap_apply_chaos,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *LogiMap_get_chaos(LogiMap *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->chaos,self->dsp.chaos);
}

static int LogiMap_set_chaos(LogiMap *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = LogiMap_setChaos(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void LogiMap_apply_freq(void *object, double value, const asig_stream *source)
{
    random_error(asig_logi_map_set_freq(object,value,source));
}

static PyObject *LogiMap_setFreq(LogiMap *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->freq,LogiMap_apply_freq,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *LogiMap_get_freq(LogiMap *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->freq,self->dsp.freq);
}

static int LogiMap_set_freq(LogiMap *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete random parameters.");
        return -1;
    }

    PyObject *result = LogiMap_setFreq(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *LogiMap_new(PyTypeObject *type_object, PyObject *args, PyObject *kwds)
{
    PyObject *chaos = NULL;
    PyObject *freq = NULL;
    double init = .5;
    PyObject *mul = NULL;
    PyObject *add = NULL;
    /* Existing public constructor names and argument order. */
    static char *keywords[] = {"chaos", "freq", "init", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"|OOdOO",keywords,&chaos, &freq, &init, &mul, &add))
    {
        return NULL;
    }

    LogiMap *self = (LogiMap *)type_object->tp_alloc(type_object,0);
    if (!self)
    {
        return NULL;
    }

    if (Asig_InitBinding((PyObject *)self,&self->server,&self->stream) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    asig_status status = asig_logi_map_init_from_server(&self->dsp,&((Server *)self->server)->dsp, init, NULL);
    if (random_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (chaos)
    {
        PyObject *result = LogiMap_setChaos(self,chaos);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (freq)
    {
        PyObject *result = LogiMap_setFreq(self,freq);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = LogiMap_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = LogiMap_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(LogiMap_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native parameter properties for LogiMap. */
static PyGetSetDef LogiMap_getset[] = {
    {"mul",(getter)LogiMap_get_mul,(setter)LogiMap_set_mul,NULL,NULL},
    {"add",(getter)LogiMap_get_add,(setter)LogiMap_set_add,NULL,NULL},
    {"chaos",(getter)LogiMap_get_chaos,(setter)LogiMap_set_chaos,NULL,NULL},
    {"freq",(getter)LogiMap_get_freq,(setter)LogiMap_set_freq,NULL,NULL},
    {NULL}
};

/* Immutable stream identities for LogiMap. */
static PyMemberDef LogiMap_members[] = {
    {"server",T_OBJECT_EX,offsetof(LogiMap,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(LogiMap,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, arithmetic and control methods for LogiMap. */
static PyMethodDef LogiMap_methods[] = {
    {"getServer",(PyCFunction)LogiMap_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)LogiMap_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)LogiMap_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"out",(PyCFunction)LogiMap_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"stop",(PyCFunction)LogiMap_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setMul",(PyCFunction)LogiMap_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)LogiMap_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)LogiMap_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)LogiMap_setDiv,METH_O,"setDiv."},
    {"setChaos",(PyCFunction)LogiMap_setChaos,METH_O,"setChaos."},
    {"setFreq",(PyCFunction)LogiMap_setFreq,METH_O,"setFreq."},
    {NULL}
};

/* Concrete Python heap-type protocol for LogiMap. */
static PyType_Slot LogiMapType_slots[] = {
    {Py_tp_dealloc,LogiMap_dealloc},
    {Py_tp_traverse,LogiMap_traverse},
    {Py_tp_clear,LogiMap_clear},
    {Py_tp_getset,LogiMap_getset},
    {Py_tp_members,LogiMap_members},
    {Py_tp_methods,LogiMap_methods},
    {Py_tp_new,LogiMap_new},
    {Py_nb_multiply,LogiMap_multiply},
    {Py_nb_add,LogiMap_add},
    {Py_nb_subtract,LogiMap_sub},
    {Py_nb_true_divide,LogiMap_div},
    {Py_nb_inplace_multiply,LogiMap_inplace_multiply},
    {Py_nb_inplace_add,LogiMap_inplace_add},
    {Py_nb_inplace_subtract,LogiMap_inplace_sub},
    {Py_nb_inplace_true_divide,LogiMap_inplace_div},
    {0,NULL}
};

/* Public base-object identity for LogiMap. */
static PyType_Spec LogiMapType_spec = {
    "_pyo.LogiMap_base",sizeof(LogiMap),0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,LogiMapType_slots
};

PyTypeObject *PyoCreateLogiMapType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&LogiMapType_spec,NULL);
}
