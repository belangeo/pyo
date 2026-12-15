/* SPDX-License-Identifier: LGPL-3.0-or-later */
#ifndef ASIGMODULE_H
#define ASIGMODULE_H

#include "streammodule.h"
#include "asig.h"
#include "tablemodule.h"
#include "matrixmodule.h"

/* Binding references only: numerical values and dispatch belong to DSP state. */
typedef struct
{
    PyObject *object;
    Stream *stream;
} AsigParameter;

/* Python lifetime references shared by migrated audio bindings. */
#define asig_audio_HEAD \
    PyObject_HEAD \
    PyObject *server; \
    Stream *stream; \
    AsigParameter mul; \
    AsigParameter add;

/* Initialize the server reference and Python stream for a native object. */
#define INIT_OBJECT_COMMON_DSP \
    if (Asig_InitBinding((PyObject *)self, &self->server, &self->stream) < 0) \
    { \
        Py_DECREF(self); \
        return NULL; \
    }

/* Parameter assignment and reverse arithmetic operations. */
enum
{
    PYO_PARAM_VALUE,
    PYO_PARAM_SUB,
    PYO_PARAM_DIV
};

/* Apply a native parameter; setters may raise a Python exception to reject assignment without committing references. */
typedef void (*AsigParameterSetter)(void *, double, const asig_stream *);

/* Apply an arithmetic parameter with multiplication or addition mode. */
typedef void (*AsigArithmeticSetter)(void *, double, const asig_stream *, int);

/* Initialize Python ownership for a migrated native object. */
int Asig_InitBinding(PyObject *owner, PyObject **server, Stream **stream);

/* Validate receiver block length and commit references only when the setter raises no Python exception. */
PyObject *Asig_SetParameter(
    PyObject *arg,
    AsigParameter *reference,
    AsigParameterSetter setter,
    void *context,
    int frames
);

/* Arithmetic context is the receiving native asig_object base. */
PyObject *Asig_SetArithmeticParameter(
    PyObject *arg,
    AsigParameter *reference,
    int operation,
    AsigArithmeticSetter setter,
    void *context
);

/* Expose native scalar values and release retained audio sources. */
PyObject *Asig_GetParameter(const AsigParameter *reference, double scalar);
void Asig_ClearParameter(AsigParameter *reference);

/* Resolve a Python table to a retained, owner-backed table stream. */
TableStream *Asig_GetTable(PyObject *object);

/* Resolve and retain initialized matrix and audio-stream connections. */
MatrixStream *Asig_GetMatrix(PyObject *object);
Stream *Asig_GetStream(PyObject *object, int frames);

/* Apply native multiplication, division, addition and subtraction. */
void Asig_SetMul(void *context, double value, const asig_stream *source, int operation);
void Asig_SetAdd(void *context, double value, const asig_stream *source, int operation);

/* Parse Python scheduling arguments and update the native stream. */
PyObject *Asig_Play(
    PyObject *owner,
    PyObject *server,
    asig_object *object,
    PyObject *args,
    PyObject *kwds,
    int output
);
PyObject *Asig_Stop(asig_object *object, PyObject *args, PyObject *kwds);
/* Schedule a processing-only producer without an audio object. */
PyObject *Asig_PlayStream(
    PyObject *owner,
    PyObject *server,
    asig_stream *stream,
    double sample_rate,
    int frames,
    PyObject *args,
    PyObject *kwds,
    int output
);
PyObject *Asig_StopStream(asig_stream *stream, double sample_rate, int frames, PyObject *args, PyObject *kwds);
#endif // ASIGMODULE_H
