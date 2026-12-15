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
#include "asigmodule.h"
#include "wg_verb.h"
#include "st_reverb.h"
#include "st_rev.h"

static int wg_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid reverb configuration or connection.");
    }

    return -1;
}

/* Python ownership around concrete native WGVerb state. */
typedef struct
{
    asig_audio_HEAD
    AsigParameter input;
    AsigParameter feedback;
    AsigParameter cutoff;
    AsigParameter mix;
    asig_wg_verb dsp;
} WGVerb;

static void WGVerb_compute(WGVerb *self)
{
    asig_wg_verb_process(&self->dsp);
}

static int WGVerb_traverse(WGVerb *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->feedback.object);
    Py_VISIT(self->feedback.stream);
    Py_VISIT(self->cutoff.object);
    Py_VISIT(self->cutoff.stream);
    Py_VISIT(self->mix.object);
    Py_VISIT(self->mix.stream);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int WGVerb_clear(WGVerb *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_wg_verb_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->feedback);
    Asig_ClearParameter(&self->cutoff);
    Asig_ClearParameter(&self->mix);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->server);

    return 0;
}

static void WGVerb_dealloc(WGVerb *self)
{
    pyo_GC_UNTRACK(self);
    WGVerb_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * WGVerb_getServer(WGVerb *self)
{
    GET_SERVER
}

static PyObject * WGVerb_getStream(WGVerb *self)
{
    GET_STREAM
}

static PyObject * WGVerb_play(WGVerb *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * WGVerb_stop(WGVerb *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * WGVerb_out(WGVerb *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * WGVerb_setMul(WGVerb *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * WGVerb_setAdd(WGVerb *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * WGVerb_setSub(WGVerb *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * WGVerb_setDiv(WGVerb *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * WGVerb_multiply(WGVerb *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * WGVerb_add(WGVerb *self, PyObject *arg)
{
    ADD
}

static PyObject * WGVerb_sub(WGVerb *self, PyObject *arg)
{
    SUB
}

static PyObject * WGVerb_div(WGVerb *self, PyObject *arg)
{
    DIV
}

static PyObject * WGVerb_inplace_multiply(WGVerb *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * WGVerb_inplace_add(WGVerb *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * WGVerb_inplace_sub(WGVerb *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * WGVerb_inplace_div(WGVerb *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * WGVerb_get_mul(WGVerb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int WGVerb_set_mul(WGVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = WGVerb_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * WGVerb_get_add(WGVerb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int WGVerb_set_add(WGVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = WGVerb_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void WGVerb_apply_input(void *object, double value, const asig_stream *source)
{
    wg_error(asig_wg_verb_set_input(object, value, source));
}

static PyObject * WGVerb_setInput(WGVerb *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, WGVerb_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * WGVerb_get_input(WGVerb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int WGVerb_set_input(WGVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a reverb control.");
        return -1;
    }

    PyObject *result = WGVerb_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void WGVerb_apply_feedback(void *object, double value, const asig_stream *source)
{
    wg_error(asig_wg_verb_set_feedback(object, value, source));
}

static PyObject * WGVerb_setFeedback(WGVerb *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->feedback, WGVerb_apply_feedback, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * WGVerb_get_feedback(WGVerb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->feedback, self->dsp.feedback);
}

static int WGVerb_set_feedback(WGVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a reverb control.");
        return -1;
    }

    PyObject *result = WGVerb_setFeedback(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void WGVerb_apply_cutoff(void *object, double value, const asig_stream *source)
{
    wg_error(asig_wg_verb_set_cutoff(object, value, source));
}

static PyObject * WGVerb_setCutoff(WGVerb *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->cutoff, WGVerb_apply_cutoff, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * WGVerb_get_cutoff(WGVerb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->cutoff, self->dsp.cutoff);
}

static int WGVerb_set_cutoff(WGVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a reverb control.");
        return -1;
    }

    PyObject *result = WGVerb_setCutoff(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void WGVerb_apply_mix(void *object, double value, const asig_stream *source)
{
    wg_error(asig_wg_verb_set_mix(object, value, source));
}

static PyObject * WGVerb_setMix(WGVerb *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->mix, WGVerb_apply_mix, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * WGVerb_get_mix(WGVerb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mix, self->dsp.mix);
}

static int WGVerb_set_mix(WGVerb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a reverb control.");
        return -1;
    }

    PyObject *result = WGVerb_setMix(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * WGVerb_reset(WGVerb *self)
{
    asig_wg_verb_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject * WGVerb_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_feedback = NULL;
    PyObject *arg_cutoff = NULL;
    PyObject *arg_mix = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted constructor keyword order. */
    static char *keywords[] = {"input", "feedback", "cutoff", "mix", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOO",
        keywords,
        &arg_input,
        &arg_feedback,
        &arg_cutoff,
        &arg_mix,
        &arg_mul,
        &arg_add
    ))
    {
        return NULL;
    }

    WGVerb *self = (WGVerb *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (wg_error(asig_wg_verb_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    PyoModuleState * state = PyoState_Get();
    if (!state)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot access reverb random state.");
        Py_DECREF(self);
        return NULL;
    }

    asig_wg_verb_set_random_state(&self->dsp, &state->rand_seed);
    if (arg_input)
    {
        PyObject *result = WGVerb_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_feedback)
    {
        PyObject *result = WGVerb_setFeedback(self, arg_feedback);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_cutoff)
    {
        PyObject *result = WGVerb_setCutoff(self, arg_cutoff);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mix)
    {
        PyObject *result = WGVerb_setMix(self, arg_mix);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mul)
    {
        PyObject *result = WGVerb_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = WGVerb_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(WGVerb_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native source, control and arithmetic properties. */
static PyGetSetDef WGVerb_getset[] =
{
    {"input", (getter)WGVerb_get_input, (setter)WGVerb_set_input, NULL, NULL},
    {"feedback", (getter)WGVerb_get_feedback, (setter)WGVerb_set_feedback, NULL, NULL},
    {"cutoff", (getter)WGVerb_get_cutoff, (setter)WGVerb_set_cutoff, NULL, NULL},
    {"mix", (getter)WGVerb_get_mix, (setter)WGVerb_set_mix, NULL, NULL},
    {"mul", (getter)WGVerb_get_mul, (setter)WGVerb_set_mul, NULL, NULL},
    {"add", (getter)WGVerb_get_add, (setter)WGVerb_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for WGVerb_members. */
static PyMemberDef WGVerb_members[] =
{
    {"server", T_OBJECT_EX, offsetof(WGVerb, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(WGVerb, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for WGVerb_methods. */
static PyMethodDef WGVerb_methods[] =
{
    {"getServer", (PyCFunction)WGVerb_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)WGVerb_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)WGVerb_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)WGVerb_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)WGVerb_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"reset", (PyCFunction)WGVerb_reset, METH_NOARGS, "Reset the delay line."},
    {"setFeedback", (PyCFunction)WGVerb_setFeedback, METH_O, "Sets feedback value between 0 -> 1."},
    {"setCutoff", (PyCFunction)WGVerb_setCutoff, METH_O, "Sets lowpass filter cutoff."},
    {"setMix", (PyCFunction)WGVerb_setMix, METH_O, "Sets balance between dry and wet signals."},
    {"setMul", (PyCFunction)WGVerb_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)WGVerb_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)WGVerb_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)WGVerb_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for WGVerbType_slots. */
static PyType_Slot WGVerbType_slots[] =
{
    {Py_tp_dealloc, WGVerb_dealloc},
    {Py_tp_doc, "WGVerb objects. Waveguide-based reverberation network."},
    {Py_tp_traverse, WGVerb_traverse},
    {Py_tp_clear, WGVerb_clear},
    {Py_tp_methods, WGVerb_methods},
    {Py_tp_members, WGVerb_members},
    {Py_tp_getset, WGVerb_getset},
    {Py_nb_add, WGVerb_add},
    {Py_nb_subtract, WGVerb_sub},
    {Py_nb_multiply, WGVerb_multiply},
    {Py_nb_true_divide, WGVerb_div},
    {Py_nb_inplace_add, WGVerb_inplace_add},
    {Py_nb_inplace_subtract, WGVerb_inplace_sub},
    {Py_nb_inplace_multiply, WGVerb_inplace_multiply},
    {Py_nb_inplace_true_divide, WGVerb_inplace_div},
    {Py_tp_new, WGVerb_new},
    {0, NULL}
};

/* Python type metadata for WGVerbType_spec. */
static PyType_Spec WGVerbType_spec =
{
    "_pyo.WGVerb_base",
    sizeof(WGVerb),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    WGVerbType_slots
};

PyTypeObject * PyoCreateWGVerbType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &WGVerbType_spec, NULL);
}

/***************/
/**** STRev ****/
/***************/

/* Python ownership around concrete native STReverb state. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    AsigParameter input;
    AsigParameter inpos;
    AsigParameter revtime;
    AsigParameter cutoff;
    AsigParameter mix;
    asig_st_reverb dsp;
} STReverb;

static void STReverb_compute(STReverb *self)
{
    asig_st_reverb_process(&self->dsp);
}

static int STReverb_traverse(STReverb *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input.object);
    Py_VISIT(self->input.stream);
    Py_VISIT(self->inpos.object);
    Py_VISIT(self->inpos.stream);
    Py_VISIT(self->revtime.object);
    Py_VISIT(self->revtime.stream);
    Py_VISIT(self->cutoff.object);
    Py_VISIT(self->cutoff.stream);
    Py_VISIT(self->mix.object);
    Py_VISIT(self->mix.stream);

    return 0;
}

static int STReverb_clear(STReverb *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_st_reverb_destroy(&self->dsp);
    Asig_ClearParameter(&self->input);
    Asig_ClearParameter(&self->inpos);
    Asig_ClearParameter(&self->revtime);
    Asig_ClearParameter(&self->cutoff);
    Asig_ClearParameter(&self->mix);
    Py_CLEAR(self->server);

    return 0;
}

static void STReverb_dealloc(STReverb *self)
{
    pyo_GC_UNTRACK(self);
    STReverb_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * STReverb_getServer(STReverb *self)
{
    GET_SERVER
}

static PyObject * STReverb_getStream(STReverb *self)
{
    GET_STREAM
}

static PyObject * STReverb_play(STReverb *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.base.stream,
        self->dsp.base.sr,
        self->dsp.base.bufsize,
        args,
        kwds,
        0
    );
}

static PyObject * STReverb_stop(STReverb *self, PyObject *args, PyObject *kwds)
{

    return Asig_StopStream(&self->dsp.base.stream, self->dsp.base.sr, self->dsp.base.bufsize, args, kwds);
}

static void STReverb_apply_input(void *object, double value, const asig_stream *source)
{
    wg_error(asig_st_reverb_set_input(object, value, source));
}

static PyObject * STReverb_setInput(STReverb *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->input, STReverb_apply_input, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * STReverb_get_input(STReverb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->input, 0);
}

static int STReverb_set_input(STReverb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a reverb control.");
        return -1;
    }

    PyObject *result = STReverb_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void STReverb_apply_inpos(void *object, double value, const asig_stream *source)
{
    wg_error(asig_st_reverb_set_inpos(object, value, source));
}

static PyObject * STReverb_setInpos(STReverb *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->inpos, STReverb_apply_inpos, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * STReverb_get_inpos(STReverb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->inpos, self->dsp.inpos);
}

static int STReverb_set_inpos(STReverb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a reverb control.");
        return -1;
    }

    PyObject *result = STReverb_setInpos(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void STReverb_apply_revtime(void *object, double value, const asig_stream *source)
{
    wg_error(asig_st_reverb_set_revtime(object, value, source));
}

static PyObject * STReverb_setRevtime(STReverb *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->revtime, STReverb_apply_revtime, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * STReverb_get_revtime(STReverb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->revtime, self->dsp.revtime);
}

static int STReverb_set_revtime(STReverb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a reverb control.");
        return -1;
    }

    PyObject *result = STReverb_setRevtime(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void STReverb_apply_cutoff(void *object, double value, const asig_stream *source)
{
    wg_error(asig_st_reverb_set_cutoff(object, value, source));
}

static PyObject * STReverb_setCutoff(STReverb *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->cutoff, STReverb_apply_cutoff, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * STReverb_get_cutoff(STReverb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->cutoff, self->dsp.cutoff);
}

static int STReverb_set_cutoff(STReverb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a reverb control.");
        return -1;
    }

    PyObject *result = STReverb_setCutoff(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static void STReverb_apply_mix(void *object, double value, const asig_stream *source)
{
    wg_error(asig_st_reverb_set_mix(object, value, source));
}

static PyObject * STReverb_setMix(STReverb *self, PyObject *arg)
{

    return Asig_SetParameter(arg, &self->mix, STReverb_apply_mix, &self->dsp, self->dsp.base.bufsize);
}

static PyObject * STReverb_get_mix(STReverb *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mix, self->dsp.mix);
}

static int STReverb_set_mix(STReverb *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete a reverb control.");
        return -1;
    }

    PyObject *result = STReverb_setMix(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * STReverb_reset(STReverb *self)
{
    asig_st_reverb_reset(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject * STReverb_setRoomSize(STReverb *self, PyObject *arg)
{
    asig_sample value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || wg_error(asig_st_reverb_set_room_size(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * STReverb_setFirstRefGain(STReverb *self, PyObject *arg)
{
    asig_sample value = PyFloat_AsDouble(arg);
    if (PyErr_Occurred() || wg_error(asig_st_reverb_set_first_ref_gain(&self->dsp, value)) < 0)
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject * STReverb_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_input = NULL;
    PyObject *arg_inpos = NULL;
    PyObject *arg_revtime = NULL;
    PyObject *arg_cutoff = NULL;
    PyObject *arg_mix = NULL;
    PyObject *arg_roomSize = NULL;
    PyObject *arg_firstRefGain = NULL;
    /* Accepted constructor keyword order. */
    static char *keywords[] = {"input", "inpos", "revtime", "cutoff", "mix", "roomSize", "firstRefGain", NULL};
    if (!PyArg_ParseTupleAndKeywords(
        args,
        kwds,
        "O|OOOOOO",
        keywords,
        &arg_input,
        &arg_inpos,
        &arg_revtime,
        &arg_cutoff,
        &arg_mix,
        &arg_roomSize,
        &arg_firstRefGain
    ))
    {
        return NULL;
    }

    STReverb *self = (STReverb *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    if (wg_error(asig_st_reverb_init_from_server(&self->dsp, &((Server *)self->server)->dsp, NULL)) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    PyoModuleState * state = PyoState_Get();
    if (!state)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot access reverb random state.");
        Py_DECREF(self);
        return NULL;
    }

    asig_st_reverb_set_random_state(&self->dsp, &state->rand_seed);
    if (arg_input)
    {
        PyObject *result = STReverb_setInput(self, arg_input);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_inpos)
    {
        PyObject *result = STReverb_setInpos(self, arg_inpos);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_revtime)
    {
        PyObject *result = STReverb_setRevtime(self, arg_revtime);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_cutoff)
    {
        PyObject *result = STReverb_setCutoff(self, arg_cutoff);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_mix)
    {
        PyObject *result = STReverb_setMix(self, arg_mix);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_roomSize)
    {
        PyObject *result = STReverb_setRoomSize(self, arg_roomSize);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_firstRefGain)
    {
        PyObject *result = STReverb_setFirstRefGain(self, arg_firstRefGain);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(STReverb_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native source, control and arithmetic properties. */
static PyGetSetDef STReverb_getset[] =
{
    {"input", (getter)STReverb_get_input, (setter)STReverb_set_input, NULL, NULL},
    {"inpos", (getter)STReverb_get_inpos, (setter)STReverb_set_inpos, NULL, NULL},
    {"revtime", (getter)STReverb_get_revtime, (setter)STReverb_set_revtime, NULL, NULL},
    {"cutoff", (getter)STReverb_get_cutoff, (setter)STReverb_set_cutoff, NULL, NULL},
    {"mix", (getter)STReverb_get_mix, (setter)STReverb_set_mix, NULL, NULL},
    {NULL}
};

/* Python type metadata for STReverb_members. */
static PyMemberDef STReverb_members[] =
{
    {"server", T_OBJECT_EX, offsetof(STReverb, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(STReverb, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for STReverb_methods. */
static PyMethodDef STReverb_methods[] =
{
    {"getServer", (PyCFunction)STReverb_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)STReverb_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)STReverb_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)STReverb_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"reset", (PyCFunction)STReverb_reset, METH_NOARGS, "Reset the delay line."},
    {"setInpos", (PyCFunction)STReverb_setInpos, METH_O, "Sets position of the source between 0 -> 1."},
    {"setRevtime", (PyCFunction)STReverb_setRevtime, METH_O, "Sets reverb duration in seconds."},
    {"setCutoff", (PyCFunction)STReverb_setCutoff, METH_O, "Sets lowpass filter cutoff."},
    {"setMix", (PyCFunction)STReverb_setMix, METH_O, "Sets balance between dry and wet signals."},
    {"setFirstRefGain", (PyCFunction)STReverb_setFirstRefGain, METH_O, "Sets gain of the first reflexions."},
    {"setRoomSize", (PyCFunction)STReverb_setRoomSize, METH_O, "Sets room size scaler."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for STReverbType_slots. */
static PyType_Slot STReverbType_slots[] =
{
    {Py_tp_dealloc, STReverb_dealloc},
    {Py_tp_doc, "STReverb objects. Waveguide-based reverberation network."},
    {Py_tp_traverse, STReverb_traverse},
    {Py_tp_clear, STReverb_clear},
    {Py_tp_methods, STReverb_methods},
    {Py_tp_members, STReverb_members},
    {Py_tp_getset, STReverb_getset},
    {Py_tp_new, STReverb_new},
    {0, NULL}
};

/* Python type metadata for STReverbType_spec. */
static PyType_Spec STReverbType_spec =
{
    "_pyo.STReverb_base",
    sizeof(STReverb),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    STReverbType_slots
};

PyTypeObject * PyoCreateSTReverbType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &STReverbType_spec, NULL);
}

/************************************************************************************************/
/* STReverb streamer object */
/************************************************************************************************/

/* Python ownership around concrete native STRev state. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_st_rev dsp;
} STRev;

static void STRev_compute(STRev *self)
{
    asig_st_rev_process(&self->dsp);
}

static int STRev_traverse(STRev *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->producer);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int STRev_clear(STRev *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_st_rev_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void STRev_dealloc(STRev *self)
{
    pyo_GC_UNTRACK(self);
    STRev_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * STRev_getServer(STRev *self)
{
    GET_SERVER
}

static PyObject * STRev_getStream(STRev *self)
{
    GET_STREAM
}

static PyObject * STRev_play(STRev *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * STRev_stop(STRev *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * STRev_out(STRev *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * STRev_setMul(STRev *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * STRev_setAdd(STRev *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * STRev_setSub(STRev *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * STRev_setDiv(STRev *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * STRev_multiply(STRev *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * STRev_add(STRev *self, PyObject *arg)
{
    ADD
}

static PyObject * STRev_sub(STRev *self, PyObject *arg)
{
    SUB
}

static PyObject * STRev_div(STRev *self, PyObject *arg)
{
    DIV
}

static PyObject * STRev_inplace_multiply(STRev *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * STRev_inplace_add(STRev *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * STRev_inplace_sub(STRev *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * STRev_inplace_div(STRev *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * STRev_get_mul(STRev *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int STRev_set_mul(STRev *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = STRev_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * STRev_get_add(STRev *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int STRev_set_add(STRev *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = STRev_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * STRev_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *arg_mainSplitter = NULL;
    PyObject *arg_chnl = NULL;
    PyObject *arg_mul = NULL;
    PyObject *arg_add = NULL;
    /* Accepted constructor keyword order. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "OO|OO", keywords, &arg_mainSplitter, &arg_chnl, &arg_mul, &arg_add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(arg_mainSplitter, PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREVERB)))
    {
        PyErr_SetString(PyExc_TypeError, "STRev requires a live STReverb producer.");
        return NULL;
    }

    long channel = PyLong_AsLong(arg_chnl);
    if (PyErr_Occurred() || channel < 0 || channel > 1)
    {
        if (!PyErr_Occurred())
        {
            PyErr_SetString(PyExc_ValueError, "STRev channel must be zero or one.");
        }

        return NULL;
    }

    STRev *self = (STRev *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (wg_error(
        asig_st_rev_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            &((STReverb *)arg_mainSplitter)->dsp,
            (size_t)channel,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(arg_mainSplitter);
    if (arg_mul)
    {
        PyObject *result = STRev_setMul(self, arg_mul);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    if (arg_add)
    {
        PyObject *result = STRev_setAdd(self, arg_add);
        if (!result)
        {
            Py_DECREF(self);
            return NULL;
        }

        Py_DECREF(result);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(STRev_compute));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native source, control and arithmetic properties. */
static PyGetSetDef STRev_getset[] =
{
    {"mul", (getter)STRev_get_mul, (setter)STRev_set_mul, NULL, NULL},
    {"add", (getter)STRev_get_add, (setter)STRev_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for STRev_members. */
static PyMemberDef STRev_members[] =
{
    {"mainSplitter", T_OBJECT_EX, offsetof(STRev, producer), READONLY, "Retained stereo producer."},
    {"server", T_OBJECT_EX, offsetof(STRev, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(STRev, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for STRev_methods. */
static PyMethodDef STRev_methods[] =
{
    {"getServer", (PyCFunction)STRev_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)STRev_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)STRev_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)STRev_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)STRev_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)STRev_setMul, METH_O, "Sets STRev mul factor."},
    {"setAdd", (PyCFunction)STRev_setAdd, METH_O, "Sets STRev add factor."},
    {"setSub", (PyCFunction)STRev_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)STRev_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for STRevType_slots. */
static PyType_Slot STRevType_slots[] =
{
    {Py_tp_dealloc, STRev_dealloc},
    {Py_tp_doc, "STRev objects. Reads one channel from a STReverb object."},
    {Py_tp_traverse, STRev_traverse},
    {Py_tp_clear, STRev_clear},
    {Py_tp_methods, STRev_methods},
    {Py_tp_members, STRev_members},
    {Py_tp_getset, STRev_getset},
    {Py_nb_add, STRev_add},
    {Py_nb_subtract, STRev_sub},
    {Py_nb_multiply, STRev_multiply},
    {Py_nb_true_divide, STRev_div},
    {Py_nb_inplace_add, STRev_inplace_add},
    {Py_nb_inplace_subtract, STRev_inplace_sub},
    {Py_nb_inplace_multiply, STRev_inplace_multiply},
    {Py_nb_inplace_true_divide, STRev_inplace_div},
    {Py_tp_new, STRev_new},
    {0, NULL}
};

/* Python type metadata for STRevType_spec. */
static PyType_Spec STRevType_spec =
{
    "_pyo.STRev_base",
    sizeof(STRev),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    STRevType_slots
};

PyTypeObject * PyoCreateSTRevType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &STRevType_spec, NULL);
}
