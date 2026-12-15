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

/* Convert checked native edits before retained Python references change. */
static int sig_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError,"Invalid signal configuration, duration or stream connection.");
    }

    return -1;
}

/* Python parameter/callback owners and concrete native Sig state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter value;
    asig_sig dsp;
} Sig;

static void Sig_compute(Sig *self)
{
    asig_sig_process(&self->dsp);
}

static int Sig_traverse(Sig *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->value.object);
    Py_VISIT(self->value.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Sig_clear(Sig *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sig_destroy(&self->dsp);
    Asig_ClearParameter(&self->value);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Sig_dealloc(Sig *self)
{
    pyo_GC_UNTRACK(self);
    Sig_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Sig_getServer(Sig *self)
{
    GET_SERVER
}

static PyObject *Sig_getStream(Sig *self)
{
    GET_STREAM
}

static PyObject *Sig_play(Sig *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *Sig_stop(Sig *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *Sig_setMul(Sig *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Sig_setAdd(Sig *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Sig_setDiv(Sig *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Sig_setSub(Sig *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Sig_multiply(Sig *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Sig_add(Sig *self, PyObject *arg)
{
    ADD
}

static PyObject *Sig_sub(Sig *self, PyObject *arg)
{
    SUB
}

static PyObject *Sig_div(Sig *self, PyObject *arg)
{
    DIV
}

static PyObject *Sig_inplace_multiply(Sig *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Sig_inplace_add(Sig *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Sig_inplace_sub(Sig *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Sig_inplace_div(Sig *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Sig_get_mul(Sig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Sig_set_mul(Sig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Sig_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Sig_get_add(Sig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Sig_set_add(Sig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Sig_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Sig_out(Sig *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static void Sig_apply_value(void *object, double value, const asig_stream *source)
{
    sig_error(asig_sig_set_value(object,value,source));
}

static PyObject *Sig_setValue(Sig *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->value,Sig_apply_value,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Sig_get_value(Sig *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->value,self->dsp.value);
}

static int Sig_set_value(Sig *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete signal parameters.");
        return -1;
    }

    PyObject *result = Sig_setValue(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Sig_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *value, *mul = NULL, *add = NULL;
    /* Existing public constructor keyword order and precision-dependent initial parsing. */
    static char *keywords[] = {"value","mul","add",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|OO",keywords,&value,&mul,&add))
    {
        return NULL;
    }

    Sig *self = (Sig *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (sig_error(asig_sig_init_from_server(&self->dsp,&((Server *)self->server)->dsp,NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (1)
    {
        PyObject *result = Sig_setValue(self,value);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = Sig_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = Sig_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(Sig_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);
    asig_sig_process(&self->dsp);

    return (PyObject *)self;
}

/* Checked native-backed properties. */
static PyGetSetDef Sig_getset[] = {
    {"value",(getter)Sig_get_value,(setter)Sig_set_value,NULL,NULL},
    {"mul",(getter)Sig_get_mul,(setter)Sig_set_mul,NULL,NULL},
    {"add",(getter)Sig_get_add,(setter)Sig_set_add,NULL,NULL},
    {NULL}
};

/* Read-only scheduling identities. */
static PyMemberDef Sig_members[] = {
    {"server",T_OBJECT_EX,offsetof(Sig,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(Sig,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, control and arithmetic methods. */
static PyMethodDef Sig_methods[] = {
    {"getServer",(PyCFunction)Sig_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)Sig_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)Sig_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)Sig_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"out",(PyCFunction)Sig_out,METH_VARARGS | METH_KEYWORDS,"out."},
    {"setValue",(PyCFunction)Sig_setValue,METH_O,"setValue."},
    {"setMul",(PyCFunction)Sig_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)Sig_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)Sig_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)Sig_setDiv,METH_O,"setDiv."},
    {NULL}
};

/* Runtime-specific heap type slots. */
static PyType_Slot SigType_slots[] = {
    {Py_tp_dealloc,Sig_dealloc},
    {Py_tp_traverse,Sig_traverse},
    {Py_tp_clear,Sig_clear},
    {Py_tp_methods,Sig_methods},
    {Py_tp_members,Sig_members},
    {Py_tp_getset,Sig_getset},
    {Py_tp_new,Sig_new},
    {Py_tp_doc,"Sig native signal adapter."},
    {Py_nb_add,Sig_add},
    {Py_nb_subtract,Sig_sub},
    {Py_nb_multiply,Sig_multiply},
    {Py_nb_true_divide,Sig_div},
    {Py_nb_inplace_add,Sig_inplace_add},
    {Py_nb_inplace_subtract,Sig_inplace_sub},
    {Py_nb_inplace_multiply,Sig_inplace_multiply},
    {Py_nb_inplace_true_divide,Sig_inplace_div},
    {0,NULL}
};

/* Public name and GC ownership flags. */
static PyType_Spec SigType_spec = {
    "_pyo.Sig_base",
    sizeof(Sig),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    SigType_slots,
};

PyTypeObject *PyoCreateSigType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&SigType_spec,NULL);
}

/* Python parameter/callback owners and concrete native SigTo state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter value;
    AsigParameter time;
    asig_sig_to dsp;
} SigTo;

static void SigTo_compute(SigTo *self)
{
    asig_sig_to_process(&self->dsp);
}

static int SigTo_traverse(SigTo *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->value.object);
    Py_VISIT(self->value.stream);
    Py_VISIT(self->time.object);
    Py_VISIT(self->time.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int SigTo_clear(SigTo *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_sig_to_destroy(&self->dsp);
    Asig_ClearParameter(&self->value);
    Asig_ClearParameter(&self->time);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void SigTo_dealloc(SigTo *self)
{
    pyo_GC_UNTRACK(self);
    SigTo_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *SigTo_getServer(SigTo *self)
{
    GET_SERVER
}

static PyObject *SigTo_getStream(SigTo *self)
{
    GET_STREAM
}

static PyObject *SigTo_play(SigTo *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *SigTo_stop(SigTo *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *SigTo_setMul(SigTo *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *SigTo_setAdd(SigTo *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SigTo_setDiv(SigTo *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *SigTo_setSub(SigTo *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *SigTo_multiply(SigTo *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *SigTo_add(SigTo *self, PyObject *arg)
{
    ADD
}

static PyObject *SigTo_sub(SigTo *self, PyObject *arg)
{
    SUB
}

static PyObject *SigTo_div(SigTo *self, PyObject *arg)
{
    DIV
}

static PyObject *SigTo_inplace_multiply(SigTo *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *SigTo_inplace_add(SigTo *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *SigTo_inplace_sub(SigTo *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *SigTo_inplace_div(SigTo *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *SigTo_get_mul(SigTo *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int SigTo_set_mul(SigTo *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SigTo_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SigTo_get_add(SigTo *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int SigTo_set_add(SigTo *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = SigTo_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SigTo_apply_value(void *object, double value, const asig_stream *source)
{
    sig_error(asig_sig_to_set_value(object,value,source));
}

static PyObject *SigTo_setValue(SigTo *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->value,SigTo_apply_value,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *SigTo_get_value(SigTo *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->value,self->dsp.value);
}

static int SigTo_set_value(SigTo *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete signal parameters.");
        return -1;
    }

    PyObject *result = SigTo_setValue(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void SigTo_apply_time(void *object, double value, const asig_stream *source)
{
    sig_error(asig_sig_to_set_time(object,value,source));
}

static PyObject *SigTo_setTime(SigTo *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->time,SigTo_apply_time,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *SigTo_get_time(SigTo *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->time,self->dsp.time);
}

static int SigTo_set_time(SigTo *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete signal parameters.");
        return -1;
    }

    PyObject *result = SigTo_setTime(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *SigTo_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *value, *mul = NULL, *add = NULL;
    PyObject *time = NULL;
    MYFLT initial = 0;
    /* Existing public constructor keyword order and precision-dependent initial parsing. */
    static char *keywords[] = {"value","time","init","mul","add",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,TYPE_O_OFOO,keywords,&value,&time,&initial,&mul,&add))
    {
        return NULL;
    }

    SigTo *self = (SigTo *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (sig_error(asig_sig_to_init_from_server(&self->dsp,&((Server *)self->server)->dsp,initial,NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (1)
    {
        PyObject *result = SigTo_setValue(self,value);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (time)
    {
        PyObject *result = SigTo_setTime(self,time);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = SigTo_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = SigTo_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(SigTo_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed properties. */
static PyGetSetDef SigTo_getset[] = {
    {"value",(getter)SigTo_get_value,(setter)SigTo_set_value,NULL,NULL},
    {"time",(getter)SigTo_get_time,(setter)SigTo_set_time,NULL,NULL},
    {"mul",(getter)SigTo_get_mul,(setter)SigTo_set_mul,NULL,NULL},
    {"add",(getter)SigTo_get_add,(setter)SigTo_set_add,NULL,NULL},
    {NULL}
};

/* Read-only scheduling identities. */
static PyMemberDef SigTo_members[] = {
    {"server",T_OBJECT_EX,offsetof(SigTo,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(SigTo,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, control and arithmetic methods. */
static PyMethodDef SigTo_methods[] = {
    {"getServer",(PyCFunction)SigTo_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)SigTo_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)SigTo_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)SigTo_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setValue",(PyCFunction)SigTo_setValue,METH_O,"setValue."},
    {"setTime",(PyCFunction)SigTo_setTime,METH_O,"setTime."},
    {"setMul",(PyCFunction)SigTo_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)SigTo_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)SigTo_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)SigTo_setDiv,METH_O,"setDiv."},
    {NULL}
};

/* Runtime-specific heap type slots. */
static PyType_Slot SigToType_slots[] = {
    {Py_tp_dealloc,SigTo_dealloc},
    {Py_tp_traverse,SigTo_traverse},
    {Py_tp_clear,SigTo_clear},
    {Py_tp_methods,SigTo_methods},
    {Py_tp_members,SigTo_members},
    {Py_tp_getset,SigTo_getset},
    {Py_tp_new,SigTo_new},
    {Py_tp_doc,"SigTo native signal adapter."},
    {Py_nb_add,SigTo_add},
    {Py_nb_subtract,SigTo_sub},
    {Py_nb_multiply,SigTo_multiply},
    {Py_nb_true_divide,SigTo_div},
    {Py_nb_inplace_add,SigTo_inplace_add},
    {Py_nb_inplace_subtract,SigTo_inplace_sub},
    {Py_nb_inplace_multiply,SigTo_inplace_multiply},
    {Py_nb_inplace_true_divide,SigTo_inplace_div},
    {0,NULL}
};

/* Public name and GC ownership flags. */
static PyType_Spec SigToType_spec = {
    "_pyo.SigTo_base",
    sizeof(SigTo),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    SigToType_slots,
};

PyTypeObject *PyoCreateSigToType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&SigToType_spec,NULL);
}

/* Python parameter/callback owners and concrete native VarPort state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *callable;
    PyObject *arg;
    asig_var_port dsp;
} VarPort;

/* Snapshot callback references across reentrant setters, argument edits and garbage collection. */
static void VarPort_complete(void *object)
{
    VarPort *self = object;
    if (!self->callable || self->callable == Py_None)
    {
        return;
    }

    PyObject *callable = Py_NewRef(self->callable);
    PyObject *arg = Py_NewRef(self->arg);
    PyObject *result = arg == Py_None ? PyObject_CallNoArgs(callable) : PyObject_CallOneArg(callable,arg);
    Py_DECREF(arg);
    Py_DECREF(callable);
    if (!result)
    {
        PyErr_Print();
        return;
    }

    Py_DECREF(result);
}

static void VarPort_compute(VarPort *self)
{
    asig_var_port_process(&self->dsp);
}

static int VarPort_traverse(VarPort *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);
    Py_VISIT(self->callable);
    Py_VISIT(self->arg);

    return 0;
}

static int VarPort_clear(VarPort *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_var_port_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->callable);
    Py_CLEAR(self->arg);
    Py_CLEAR(self->server);

    return 0;
}

static void VarPort_dealloc(VarPort *self)
{
    pyo_GC_UNTRACK(self);
    VarPort_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *VarPort_getServer(VarPort *self)
{
    GET_SERVER
}

static PyObject *VarPort_getStream(VarPort *self)
{
    GET_STREAM
}

static PyObject *VarPort_play(VarPort *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *VarPort_stop(VarPort *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *VarPort_setMul(VarPort *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *VarPort_setAdd(VarPort *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *VarPort_setDiv(VarPort *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *VarPort_setSub(VarPort *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *VarPort_multiply(VarPort *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *VarPort_add(VarPort *self, PyObject *arg)
{
    ADD
}

static PyObject *VarPort_sub(VarPort *self, PyObject *arg)
{
    SUB
}

static PyObject *VarPort_div(VarPort *self, PyObject *arg)
{
    DIV
}

static PyObject *VarPort_inplace_multiply(VarPort *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *VarPort_inplace_add(VarPort *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *VarPort_inplace_sub(VarPort *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *VarPort_inplace_div(VarPort *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *VarPort_get_mul(VarPort *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int VarPort_set_mul(VarPort *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = VarPort_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *VarPort_get_add(VarPort *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int VarPort_set_add(VarPort *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = VarPort_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *VarPort_setValue(VarPort *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (sig_error(asig_var_port_set_value(&self->dsp,value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *VarPort_get_value(VarPort *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.value);
}

static int VarPort_set_value(VarPort *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete signal parameters.");
        return -1;
    }

    PyObject *result = VarPort_setValue(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *VarPort_setTime(VarPort *self, PyObject *arg)
{
    double value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (sig_error(asig_var_port_set_time(&self->dsp,value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *VarPort_get_time(VarPort *self, void *closure)
{
    (void)closure;

    return PyFloat_FromDouble(self->dsp.time);
}

static int VarPort_set_time(VarPort *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete signal parameters.");
        return -1;
    }

    PyObject *result = VarPort_setTime(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *VarPort_setFunction(VarPort *self, PyObject *arg)
{
    if (!PyCallable_Check(arg))
    {
        PyErr_SetString(PyExc_TypeError,"The function attribute must be callable.");
        return NULL;
    }

    PyObject *previous = self->callable;
    self->callable = Py_NewRef(arg);
    Py_XDECREF(previous);
    Py_RETURN_NONE;
}

static PyObject *VarPort_get_function(VarPort *self, void *closure)
{
    (void)closure;

    return Py_NewRef(self->callable);
}

static int VarPort_set_function(VarPort *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete the completion function.");
        return -1;
    }

    PyObject *result = VarPort_setFunction(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *VarPort_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *value, *mul = NULL, *add = NULL;
    PyObject *time = NULL;
    MYFLT initial = 0;
    PyObject *callable = Py_None, *arg = Py_None;
    /* Existing public constructor keyword order and precision-dependent initial parsing. */
    static char *keywords[] = {"value","time","init","callable","arg","mul","add",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,TYPE_O_OFOOOO,keywords,&value,&time,&initial,&callable,&arg,&mul,&add))
    {
        return NULL;
    }

    if (callable != Py_None && !PyCallable_Check(callable))
    {
        PyErr_SetString(PyExc_TypeError,"The completion function must be callable or None.");
        return NULL;
    }

    VarPort *self = (VarPort *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (sig_error(asig_var_port_init_from_server(&self->dsp,&((Server *)self->server)->dsp,initial,NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->callable = Py_NewRef(callable);
    self->arg = Py_NewRef(arg);
    asig_var_port_set_callback(&self->dsp,VarPort_complete,self);
    if (1)
    {
        PyObject *result = VarPort_setValue(self,value);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (time)
    {
        PyObject *result = VarPort_setTime(self,time);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (mul)
    {
        PyObject *result = VarPort_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = VarPort_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(VarPort_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed properties. */
static PyGetSetDef VarPort_getset[] = {
    {"value",(getter)VarPort_get_value,(setter)VarPort_set_value,NULL,NULL},
    {"time",(getter)VarPort_get_time,(setter)VarPort_set_time,NULL,NULL},
    {"mul",(getter)VarPort_get_mul,(setter)VarPort_set_mul,NULL,NULL},
    {"add",(getter)VarPort_get_add,(setter)VarPort_set_add,NULL,NULL},
    {"function",(getter)VarPort_get_function,(setter)VarPort_set_function,NULL,NULL},
    {NULL}
};

/* Read-only scheduling identities. */
static PyMemberDef VarPort_members[] = {
    {"server",T_OBJECT_EX,offsetof(VarPort,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(VarPort,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, control and arithmetic methods. */
static PyMethodDef VarPort_methods[] = {
    {"getServer",(PyCFunction)VarPort_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)VarPort_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)VarPort_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)VarPort_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setValue",(PyCFunction)VarPort_setValue,METH_O,"setValue."},
    {"setTime",(PyCFunction)VarPort_setTime,METH_O,"setTime."},
    {"setMul",(PyCFunction)VarPort_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)VarPort_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)VarPort_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)VarPort_setDiv,METH_O,"setDiv."},
    {"setFunction",(PyCFunction)VarPort_setFunction,METH_O,"setFunction."},
    {NULL}
};

/* Runtime-specific heap type slots. */
static PyType_Slot VarPortType_slots[] = {
    {Py_tp_dealloc,VarPort_dealloc},
    {Py_tp_traverse,VarPort_traverse},
    {Py_tp_clear,VarPort_clear},
    {Py_tp_methods,VarPort_methods},
    {Py_tp_members,VarPort_members},
    {Py_tp_getset,VarPort_getset},
    {Py_tp_new,VarPort_new},
    {Py_tp_doc,"VarPort native signal adapter."},
    {Py_nb_add,VarPort_add},
    {Py_nb_subtract,VarPort_sub},
    {Py_nb_multiply,VarPort_multiply},
    {Py_nb_true_divide,VarPort_div},
    {Py_nb_inplace_add,VarPort_inplace_add},
    {Py_nb_inplace_subtract,VarPort_inplace_sub},
    {Py_nb_inplace_multiply,VarPort_inplace_multiply},
    {Py_nb_inplace_true_divide,VarPort_inplace_div},
    {0,NULL}
};

/* Public name and GC ownership flags. */
static PyType_Spec VarPortType_spec = {
    "_pyo.VarPort_base",
    sizeof(VarPort),
    0,
    Py_TPFLAGS_DEFAULT|Py_TPFLAGS_BASETYPE|Py_TPFLAGS_HAVE_GC,
    VarPortType_slots,
};

PyTypeObject *PyoCreateVarPortType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&VarPortType_spec,NULL);
}
