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

#ifndef _TABLEMODULE_H
#define _TABLEMODULE_H

#include "Python.h"
#include "pyomodule.h"
#include "table.h"

/* Python table descriptor and buffer exporter; owner keeps borrowed storage alive. */
typedef struct
{
    PyObject_HEAD
    asig_table *core;
    PyObject *owner;
    Py_ssize_t shape[1];
    Py_ssize_t exports;
} TableStream;

/* Reject storage replacement while Python buffer views are exported. */
extern int TableStream_checkResize(TableStream *self);

/* Retain a table owner before exposing its stream to another object. */
extern void TableStream_setOwner(TableStream *self, PyObject *owner);

extern T_SIZE_T TableStream_getSize(TableStream *self);
extern double TableStream_getSamplingRate(TableStream *self);
extern MYFLT * TableStream_getData(TableStream *self);
PyTypeObject * PyoCreateTableStreamType(PyObject *module);

#endif // _TABLEMODULE_H
