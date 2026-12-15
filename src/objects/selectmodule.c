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

/* Convert native errors before committing provider ownership. */
static int select_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError,"Invalid detector configuration or input stream.");
    }

    return -1;
}

/* Python provider/arithmetic owners and the concrete native Select detector. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_select dsp;
} Select;

static void Select_compute(Select *self)
{
    asig_select_process(&self->dsp);
}

static int Select_traverse(Select *self, visitproc visit, void *arg)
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

static int Select_clear(Select *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_select_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Select_dealloc(Select *self)
{
    pyo_GC_UNTRACK(self);
    Select_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Select_getServer(Select *self)
{
    GET_SERVER
}

static PyObject *Select_getStream(Select *self)
{
    GET_STREAM
}

static PyObject *Select_play(Select *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *Select_stop(Select *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *Select_setMul(Select *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Select_setAdd(Select *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Select_setDiv(Select *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Select_setSub(Select *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Select_multiply(Select *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Select_add(Select *self, PyObject *arg)
{
    ADD
}

static PyObject *Select_sub(Select *self, PyObject *arg)
{
    SUB
}

static PyObject *Select_div(Select *self, PyObject *arg)
{
    DIV
}

static PyObject *Select_inplace_multiply(Select *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Select_inplace_add(Select *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Select_inplace_sub(Select *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Select_inplace_div(Select *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Select_get_mul(Select *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Select_set_mul(Select *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Select_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Select_get_add(Select *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Select_set_add(Select *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Select_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Select_apply_input(void *object, double value, const asig_stream *input)
{
    (void)value;
    select_error(asig_select_set_input(object,input));
}

static PyObject *Select_setInput(Select *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->input,Select_apply_input,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Select_get_input(Select *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input,0);
}

static int Select_set_input(Select *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete detector input.");

        return -1;
    }

    PyObject *result = Select_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Select_setValue(Select *self, PyObject *arg)
{
    long long value = PyLong_AsLongLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (select_error(asig_select_set_value(&self->dsp,(int64_t)value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *Select_get_value(Select *self, void *closure)
{
    (void)closure;

    return PyLong_FromLongLong(self->dsp.value);
}

static int Select_set_value(Select *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete the detector target.");

        return -1;
    }

    PyObject *result = Select_setValue(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Select_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    long long value = 0;
    /* Public constructor keyword order. */
    static char *keywords[] = {"input","value","mul","add",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"O|LOO",keywords,&input,&value,&mul,&add))
    {
        return NULL;
    }

    Select *self = (Select *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input.stream = Asig_GetStream(input,asig_server_get_buffer_size(server));
    if (!self->input.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input.object = Py_NewRef(input);
    asig_status status = asig_select_init_from_server(&self->dsp,server,self->input.stream->core,(int64_t)value,NULL);
    if (select_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (mul)
    {
        PyObject *result = Select_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = Select_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(Select_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed properties. */
static PyGetSetDef Select_getset[] = {
    {"input",(getter)Select_get_input,(setter)Select_set_input,NULL,NULL},
    {"mul",(getter)Select_get_mul,(setter)Select_set_mul,NULL,NULL},
    {"add",(getter)Select_get_add,(setter)Select_set_add,NULL,NULL},
    {"value",(getter)Select_get_value,(setter)Select_set_value,NULL,NULL},
    {NULL}
};

/* Immutable stream identities. */
static PyMemberDef Select_members[] = {
    {"server",T_OBJECT_EX,offsetof(Select,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(Select,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef Select_methods[] = {
    {"getServer",(PyCFunction)Select_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)Select_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)Select_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)Select_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setInput",(PyCFunction)Select_setInput,METH_O,"setInput."},
    {"setMul",(PyCFunction)Select_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)Select_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)Select_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)Select_setDiv,METH_O,"setDiv."},
    {"setValue",(PyCFunction)Select_setValue,METH_O,"setValue."},
    {NULL}
};

/* Runtime-specific heap type definition. */
static PyType_Slot SelectType_slots[] = {
    {Py_tp_dealloc,Select_dealloc},
    {Py_tp_traverse,Select_traverse},
    {Py_tp_clear,Select_clear},
    {Py_tp_methods,Select_methods},
    {Py_tp_members,Select_members},
    {Py_tp_getset,Select_getset},
    {Py_tp_new,Select_new},
    {Py_tp_doc,"Select transition detector."},
    {Py_nb_add,Select_add},
    {Py_nb_subtract,Select_sub},
    {Py_nb_multiply,Select_multiply},
    {Py_nb_true_divide,Select_div},
    {Py_nb_inplace_add,Select_inplace_add},
    {Py_nb_inplace_subtract,Select_inplace_sub},
    {Py_nb_inplace_multiply,Select_inplace_multiply},
    {Py_nb_inplace_true_divide,Select_inplace_div},
    {0,NULL}
};

/* Public type name and GC ownership flags. */
static PyType_Spec SelectType_spec = {
    "_pyo.Select_base",
    sizeof(Select),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    SelectType_slots
};

PyTypeObject *PyoCreateSelectType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&SelectType_spec,NULL);
}

/* Python provider/arithmetic owners and the concrete native Change detector. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    asig_change dsp;
} Change;

static void Change_compute(Change *self)
{
    asig_change_process(&self->dsp);
}

static int Change_traverse(Change *self, visitproc visit, void *arg)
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

static int Change_clear(Change *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server,Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_change_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void Change_dealloc(Change *self)
{
    pyo_GC_UNTRACK(self);
    Change_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Change_getServer(Change *self)
{
    GET_SERVER
}

static PyObject *Change_getStream(Change *self)
{
    GET_STREAM
}

static PyObject *Change_play(Change *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject *Change_stop(Change *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject *Change_setMul(Change *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject *Change_setAdd(Change *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Change_setDiv(Change *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject *Change_setSub(Change *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject *Change_multiply(Change *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject *Change_add(Change *self, PyObject *arg)
{
    ADD
}

static PyObject *Change_sub(Change *self, PyObject *arg)
{
    SUB
}

static PyObject *Change_div(Change *self, PyObject *arg)
{
    DIV
}

static PyObject *Change_inplace_multiply(Change *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject *Change_inplace_add(Change *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject *Change_inplace_sub(Change *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject *Change_inplace_div(Change *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject *Change_get_mul(Change *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Change_set_mul(Change *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Change_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Change_get_add(Change *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Change_set_add(Change *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Change_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void Change_apply_input(void *object, double value, const asig_stream *input)
{
    (void)value;
    select_error(asig_change_set_input(object,input));
}

static PyObject *Change_setInput(Change *self, PyObject *arg)
{

    return Asig_SetParameter(arg,&self->input,Change_apply_input,&self->dsp,self->dsp.base.bufsize);
}

static PyObject *Change_get_input(Change *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input,0);
}

static int Change_set_input(Change *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError,"Cannot delete detector input.");

        return -1;
    }

    PyObject *result = Change_setInput(self,value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject *Change_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *mul = NULL, *add = NULL;
    /* Public constructor keyword order. */
    static char *keywords[] = {"input","mul","add",NULL};
    if (!PyArg_ParseTupleAndKeywords(args,kwds,"OOO",keywords,&input,&mul,&add))
    {
        return NULL;
    }

    Change *self = (Change *)type->tp_alloc(type,0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    self->input.stream = Asig_GetStream(input,asig_server_get_buffer_size(server));
    if (!self->input.stream)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->input.object = Py_NewRef(input);
    asig_status status = asig_change_init_from_server(&self->dsp,server,self->input.stream->core,NULL);
    if (select_error(status) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    if (mul)
    {
        PyObject *result = Change_setMul(self,mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (add)
    {
        PyObject *result = Change_setAdd(self,add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream,PYO_AUDIO_CALLBACK(Change_compute));
    Stream_bindCore(self->stream,&self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native-backed properties. */
static PyGetSetDef Change_getset[] = {
    {"input",(getter)Change_get_input,(setter)Change_set_input,NULL,NULL},
    {"mul",(getter)Change_get_mul,(setter)Change_set_mul,NULL,NULL},
    {"add",(getter)Change_get_add,(setter)Change_set_add,NULL,NULL},
    {NULL}
};

/* Immutable stream identities. */
static PyMemberDef Change_members[] = {
    {"server",T_OBJECT_EX,offsetof(Change,server),READONLY,"server."},
    {"stream",T_OBJECT_EX,offsetof(Change,stream),READONLY,"stream."},
    {NULL}
};

/* Public scheduling, connection and arithmetic methods. */
static PyMethodDef Change_methods[] = {
    {"getServer",(PyCFunction)Change_getServer,METH_NOARGS,"getServer."},
    {"_getStream",(PyCFunction)Change_getStream,METH_NOARGS,"_getStream."},
    {"play",(PyCFunction)Change_play,METH_VARARGS | METH_KEYWORDS,"play."},
    {"stop",(PyCFunction)Change_stop,METH_VARARGS | METH_KEYWORDS,"stop."},
    {"setInput",(PyCFunction)Change_setInput,METH_O,"setInput."},
    {"setMul",(PyCFunction)Change_setMul,METH_O,"setMul."},
    {"setAdd",(PyCFunction)Change_setAdd,METH_O,"setAdd."},
    {"setSub",(PyCFunction)Change_setSub,METH_O,"setSub."},
    {"setDiv",(PyCFunction)Change_setDiv,METH_O,"setDiv."},
    {NULL}
};

/* Runtime-specific heap type definition. */
static PyType_Slot ChangeType_slots[] = {
    {Py_tp_dealloc,Change_dealloc},
    {Py_tp_traverse,Change_traverse},
    {Py_tp_clear,Change_clear},
    {Py_tp_methods,Change_methods},
    {Py_tp_members,Change_members},
    {Py_tp_getset,Change_getset},
    {Py_tp_new,Change_new},
    {Py_tp_doc,"Change transition detector."},
    {Py_nb_add,Change_add},
    {Py_nb_subtract,Change_sub},
    {Py_nb_multiply,Change_multiply},
    {Py_nb_true_divide,Change_div},
    {Py_nb_inplace_add,Change_inplace_add},
    {Py_nb_inplace_subtract,Change_inplace_sub},
    {Py_nb_inplace_multiply,Change_inplace_multiply},
    {Py_nb_inplace_true_divide,Change_inplace_div},
    {0,NULL}
};

/* Public type name and GC ownership flags. */
static PyType_Spec ChangeType_spec = {
    "_pyo.Change_base",
    sizeof(Change),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ChangeType_slots
};

PyTypeObject *PyoCreateChangeType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module,&ChangeType_spec,NULL);
}
