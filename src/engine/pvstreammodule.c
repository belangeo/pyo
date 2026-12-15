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
#include "pvstreammodule.h"

static int PVStream_traverse(PVStream *self, visitproc visit, void *arg)
{
    Py_VISIT(self->owner);
    return 0;
}

void PVStream_detach(PVStream *self)
{
    if (!self)
    {
        return;
    }

    self->core = NULL;
    Py_CLEAR(self->owner);
}

static int PVStream_clear(PVStream *self)
{
    PVStream_detach(self);
    return 0;
}

static void PVStream_dealloc(PVStream *self)
{
    pyo_GC_UNTRACK(self);
    PVStream_detach(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

void PVStream_bindCore(PVStream *self, asig_pv_stream *core, PyObject *owner)
{
    Py_INCREF(owner);
    self->core = core;
    Py_XSETREF(self->owner, owner);
}

PVStream *PVStream_fromObject(PyObject *object, double sample_rate, int frames)
{
    PyObject *result = PyObject_CallMethod(object, "_getPVStream", NULL);
    if (!result)
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(result, PyoType_GetCurrent(PYO_RUNTIME_TYPE_PV_STREAM)) ||
        !asig_pv_stream_is_valid(((PVStream *)result)->core, sample_rate, frames))
    {
        Py_DECREF(result);
        PyErr_SetString(PyExc_TypeError, "Expected a live compatible phase-vocoder stream.");
        return NULL;
    }

    return (PVStream *)result;
}

/* GC-aware PV descriptor bridge type. */
static PyType_Slot PVStreamType_slots[] = {
    {Py_tp_dealloc, PVStream_dealloc},
    {Py_tp_traverse, PVStream_traverse},
    {Py_tp_clear, PVStream_clear},
    {Py_tp_doc, "Owner-backed phase-vocoder frame descriptor."},
    {Py_tp_new, PyType_GenericNew},
    {0, NULL}
};

/* Heap type metadata for phase-vocoder descriptors. */
static PyType_Spec PVStreamType_spec = {
    "pyo.PVStream", sizeof(PVStream), 0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    PVStreamType_slots
};

PyTypeObject *PyoCreatePVStreamType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &PVStreamType_spec, NULL);
}
