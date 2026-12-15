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

#ifndef _STREAMMODULE_H
#define _STREAMMODULE_H

#include <Python.h>
#include "pyomodule.h"
#include "stream.h"

/* Python handle borrowing one concrete native stream; it owns no DSP state. */
typedef struct
{
    PyObject_HEAD
    PyObject *object; /* Borrowed callback owner, pinned during native dispatch. */
    void (*funcptr)(void *);
    int sid; /* Reserved ID, retained after detachment. */
    int channel; /* Last output channel, retained after detachment. */
    asig_stream *core; /* Borrowed native stream, or NULL before binding/after detachment. */
} Stream;

extern void Stream_bindCore(Stream *self, asig_stream *core);
/* Unregister before detaching, and detach before destroying the owner. */
extern void Stream_unbindCore(Stream *self);
extern PyObject * Stream_getStreamObject(Stream *self);
extern int Stream_getStreamId(Stream *self);
extern MYFLT * Stream_getData(Stream *self);
extern void Stream_setFunctionPtr(Stream *self, void (*ptr)(void *));
PyTypeObject * PyoCreateStreamType(PyObject *module);


typedef struct
{
    PyObject_HEAD
    MYFLT *data;
    PyObject *owner; /* Optional owner of a borrowed native trigger buffer. */
} TriggerStream;

extern MYFLT * TriggerStream_getData(TriggerStream *self);
extern void TriggerStream_setData(TriggerStream * self, MYFLT *data);
PyTypeObject * PyoCreateTriggerStreamType(PyObject *module);

#define MAKE_NEW_TRIGGER_STREAM(self, type, rt_error) \
    (self) = (TriggerStream *)(type)->tp_alloc((type), 0); \


#define Stream_setStreamObject(op, v) (((Stream *)(op))->object = (v))

#endif // _STREAMMODULE_H
