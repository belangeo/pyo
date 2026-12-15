/* SPDX-License-Identifier: LGPL-3.0-or-later */

#include "asigmodule.h"
#include "servermodule.h"

#include <math.h>

int Asig_InitBinding(PyObject *owner, PyObject **server, Stream **stream)
{
    PyTypeObject *type = PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM);
    *server = PyServer_get_server();
    if (*server == NULL)
    {
        PyErr_SetString(PyExc_RuntimeError, "No current server.");
        return -1;
    }

    Py_INCREF(*server);

    *stream = (Stream *)type->tp_alloc(type, 0);
    if (*stream == NULL)
        return -1;

    Stream_setStreamObject(*stream, owner);

    int sid = Server_getNewStreamId((Server *)*server);
    if (sid < 0)
    {
        PyErr_SetString(PyExc_OverflowError, "No available stream ID.");
        return -1;
    }

    (*stream)->sid = sid;

    return 0;
}

void Asig_ClearParameter(AsigParameter *reference)
{
    Py_CLEAR(reference->object);
    Py_CLEAR(reference->stream);
}

PyObject *Asig_GetParameter(const AsigParameter *reference, double scalar)
{
    if (reference->object)
    {
        Py_INCREF(reference->object);
        return reference->object;
    }

    return PyFloat_FromDouble(scalar);
}

static int Asig_ParseParameter(PyObject *arg, AsigParameter *next, double *value, int frames)
{
    if (arg == NULL)
        return 0;

    if (PyNumber_Check(arg))
    {
        *value = PyFloat_AsDouble(arg);
        if (PyErr_Occurred())
            return -1;
    }
    else
    {
        PyObject *stream = PyObject_CallMethod(arg, "_getStream", NULL);
        if (stream == NULL)
            return -1;

        if (!PyObject_TypeCheck(stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM)) ||
            !asig_stream_is_valid(((Stream *)stream)->core, frames))
        {
            Py_DECREF(stream);
            PyErr_SetString(PyExc_TypeError, "Expected an initialized audio stream with a compatible block length.");
            return -1;
        }

        next->stream = (Stream *)stream;
        next->object = arg;
        Py_INCREF(arg);
    }

    return 1;
}

static void Asig_CommitParameter(AsigParameter *reference, AsigParameter next)
{
    AsigParameter previous = *reference;
    *reference = next;
    /* Commit native state before a replaced source's finalizer can run. */
    Asig_ClearParameter(&previous);
}

PyObject *Asig_SetParameter(
    PyObject *arg,
    AsigParameter *reference,
    AsigParameterSetter setter,
    void *context,
    int frames
)
{
    AsigParameter next = {NULL, NULL};
    double value = 0;

    int status = Asig_ParseParameter(arg, &next, &value, frames);
    if (status < 0)
        return NULL;

    if (status == 0)
        Py_RETURN_NONE;

    setter(context, value, next.stream ? next.stream->core : NULL);
    if (PyErr_Occurred())
    {
        Asig_ClearParameter(&next);

        return NULL;
    }

    Asig_CommitParameter(reference, next);

    Py_RETURN_NONE;
}

PyObject *Asig_SetArithmeticParameter(
    PyObject *arg,
    AsigParameter *reference,
    int operation,
    AsigArithmeticSetter setter,
    void *context
)
{
    AsigParameter next = {NULL, NULL};
    double value = 0;

    int status = Asig_ParseParameter(arg, &next, &value, ((asig_object *)context)->bufsize);
    if (status < 0)
        return NULL;

    if (status == 0 || (operation == PYO_PARAM_DIV && !next.stream && value == 0))
        Py_RETURN_NONE;

    /* Scalar arithmetic transformations are performed by the DSP setters. */
    setter(context, value, next.stream ? next.stream->core : NULL, operation);
    Asig_CommitParameter(reference, next);

    Py_RETURN_NONE;
}

void Asig_SetMul(void *context, double value, const asig_stream *source, int operation)
{
    asig_object *object = context;
    if (source)
    {
        if (operation == PYO_PARAM_DIV)
            asig_object_set_div_stream(object, source);
        else
            asig_object_set_mul_stream(object, source);
    }
    else
    {
        if (operation == PYO_PARAM_DIV)
            asig_object_set_div(object, value);
        else
            asig_object_set_mul(object, value);
    }
}

void Asig_SetAdd(void *context, double value, const asig_stream *source, int operation)
{
    asig_object *object = context;
    if (source)
    {
        if (operation == PYO_PARAM_SUB)
            asig_object_set_sub_stream(object, source);
        else
            asig_object_set_add_stream(object, source);
    }
    else
    {
        if (operation == PYO_PARAM_SUB)
            asig_object_set_sub(object, value);
        else
            asig_object_set_add(object, value);
    }
}

PyObject *Asig_PlayStream(
    PyObject *owner,
    PyObject *server,
    asig_stream *stream,
    double sample_rate,
    int frames,
    PyObject *args,
    PyObject *kwds,
    int output
)
{
    Server *host = (Server *)server;
    int channel = stream->chnl;
    float delay = 0, duration = 0;

    static char *play_keywords[] = {"dur", "delay", NULL};
    static char *out_keywords[] = {"chnl", "dur", "delay", NULL};

    if (output)
    {
        channel = 0;
        if (!PyArg_ParseTupleAndKeywords(args, kwds, "|iff", out_keywords, &channel, &duration, &delay))
        {
            return NULL;
        }

        channel %= host->dsp.nchnls;
    }
    else
    {
        if (!PyArg_ParseTupleAndKeywords(args, kwds, "|ff", play_keywords, &duration, &delay))
        {
            return NULL;
        }
    }

    if (host->globalDel != 0)
    {
        delay = host->globalDel;
    }

    if (host->globalDur != 0)
    {
        duration = host->globalDur;
    }

    int wait_blocks = delay == 0 ? 0 : (int)roundf((delay * sample_rate) / frames);
    int duration_blocks = duration == 0 ? 0 : (int)roundf((duration * sample_rate) / frames + 0.5);

    asig_stream_start(stream, wait_blocks, duration_blocks, channel, output);

    Py_INCREF(owner);
    return owner;
}

PyObject *Asig_StopStream(asig_stream *stream, double sample_rate, int frames, PyObject *args, PyObject *kwds)
{
    float wait = 0;

    static char *keywords[] = {"wait", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|f", keywords, &wait))
    {
        return NULL;
    }

    if (wait == 0)
    {
        asig_stream_stop(stream);
    }
    else
    {
        stream->buffer_count = 0;
        stream->duration = (int)roundf((wait * sample_rate) / frames + 0.5);
    }

    Py_RETURN_NONE;
}

PyObject *Asig_Play(PyObject *owner, PyObject *server, asig_object *object, PyObject *args, PyObject *kwds, int output)
{
    return Asig_PlayStream(owner, server, &object->stream, object->sr, object->bufsize, args, kwds, output);
}

PyObject *Asig_Stop(asig_object *object, PyObject *args, PyObject *kwds)
{
    return Asig_StopStream(&object->stream, object->sr, object->bufsize, args, kwds);
}

TableStream *Asig_GetTable(PyObject *object)
{
    PyObject *stream = PyObject_CallMethod(object, "getTableStream", NULL);
    if (!stream)
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_TABLE_STREAM)))
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_TypeError, "Expected a table stream.");
        return NULL;
    }

    TableStream *table = (TableStream *)stream;
    if (!table->core || !table->core->data || table->core->size == 0)
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Expected an initialized, nonempty table.");
        return NULL;
    }

    return table;
}

MatrixStream *Asig_GetMatrix(PyObject *object)
{
    PyObject *stream = PyObject_CallMethod(object, "getMatrixStream", NULL);
    if (!stream)
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MATRIX_STREAM)))
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_TypeError, "Expected a matrix stream.");
        return NULL;
    }

    MatrixStream *matrix = (MatrixStream *)stream;
    if (!asig_matrix_is_valid(matrix->core))
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_ValueError, "Expected an initialized matrix.");
        return NULL;
    }

    return matrix;
}

Stream *Asig_GetStream(PyObject *object, int frames)
{
    PyObject *stream = PyObject_CallMethod(object, "_getStream", NULL);
    if (!stream)
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM)) ||
        !asig_stream_is_valid(((Stream *)stream)->core, frames))
    {
        Py_DECREF(stream);
        PyErr_SetString(PyExc_TypeError, "Expected a compatible initialized audio stream.");
        return NULL;
    }

    return (Stream *)stream;
}
