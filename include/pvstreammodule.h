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
#ifndef _PVSTREAMMODULE_H
#define _PVSTREAMMODULE_H

#include <Python.h>
#include "pyomodule.h"

#include "pv_stream.h"

/* GC-aware borrowed native PV descriptor; NULL core denotes an unbound or detached handle. */
typedef struct
{
    PyObject_HEAD
    asig_pv_stream *core;
    PyObject *owner;
} PVStream;

void PVStream_bindCore(PVStream *self, asig_pv_stream *core, PyObject *owner);
void PVStream_detach(PVStream *self);
PVStream *PVStream_fromObject(PyObject *object, double sample_rate, int frames);
PyTypeObject *PyoCreatePVStreamType(PyObject *module);

#endif // _PVSTREAMMODULE_H
