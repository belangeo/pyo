/**************************************************************************
 * Copyright 2009-2019 Olivier Belanger                                   *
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
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "asigmodule.h"

static const MYFLT MML_DURATIONS[10] = {0.03125, 0.0625, 0.09375, 0.125, 0.1875, 0.25, 0.375, 0.5, 0.75, 1.0};
static const MYFLT MML_VOLUMES[101] = {0.0, 1.0000000000000002e-06, 8.000000000000001e-06, 2.6999999999999996e-05, 6.400000000000001e-05, 0.00012500000000000003, 0.00021599999999999996, 0.0003430000000000001, 0.0005120000000000001, 0.0007289999999999999, 0.0010000000000000002, 0.001331, 0.0017279999999999997, 0.002197, 0.0027440000000000008, 0.0033749999999999995, 0.004096000000000001, 0.004913000000000001, 0.0058319999999999995, 0.0068590000000000005, 0.008000000000000002, 0.009260999999999998, 0.010648, 0.012167, 0.013823999999999998, 0.015625, 0.017576, 0.019683000000000003, 0.021952000000000006, 0.024388999999999994, 0.026999999999999996, 0.029790999999999998, 0.032768000000000005, 0.035937000000000004, 0.039304000000000006, 0.04287499999999999, 0.046655999999999996, 0.050653, 0.054872000000000004, 0.059319000000000004, 0.06400000000000002, 0.06892099999999998, 0.07408799999999999, 0.079507, 0.085184, 0.09112500000000001, 0.097336, 0.10382299999999998, 0.11059199999999998, 0.11764899999999999, 0.125, 0.13265100000000002, 0.140608, 0.148877, 0.15746400000000002, 0.16637500000000005, 0.17561600000000005, 0.18519299999999994, 0.19511199999999995, 0.20537899999999998, 0.21599999999999997, 0.226981, 0.23832799999999998, 0.250047, 0.26214400000000004, 0.274625, 0.28749600000000003, 0.30076300000000006, 0.31443200000000004, 0.32850899999999994, 0.3429999999999999, 0.3579109999999999, 0.37324799999999997, 0.38901699999999995, 0.405224, 0.421875, 0.43897600000000003, 0.456533, 0.47455200000000003, 0.49303900000000006, 0.5120000000000001, 0.531441, 0.5513679999999999, 0.5717869999999999, 0.5927039999999999, 0.6141249999999999, 0.636056, 0.658503, 0.681472, 0.7049690000000001, 0.7290000000000001, 0.7535710000000001, 0.778688, 0.8043570000000001, 0.8305839999999999, 0.8573749999999999, 0.8847359999999999, 0.912673, 0.9411919999999999, 0.970299, 1.0};

/****************/
/**** MMLMain *****/
/****************/
/* Translate native infrastructure failures into binding exceptions. */
static int host_error(asig_status status)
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
        PyErr_SetString(PyExc_ValueError, "Invalid interpreter dimensions, channel or stream connection.");
    }

    return -1;
}

/* Python evaluator/sequencer with native scheduling and stable component storage. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    asig_multi_output dsp;
    PyObject *sequence;
    MYFLT *current_values;
    PyObject *pending;
    PyObject *pitches;
    int to_stop;
    int loop;
    int poly;
    int update_at_end;
    Py_ssize_t num_events;
    Py_ssize_t count;
    int voice_count;
    double sample_to_sec;
    double current_time;
    int current_duration_code;
    double current_duration;
    double default_duration;
    int current_volume;
    double current_amplitude;
    double current_tempo;
    MYFLT current_divider;
    MYFLT current_x;
    MYFLT current_y;
    MYFLT current_z;
    double dur_of_whole;
    MYFLT *buffer_streams;
    MYFLT *fre_buffer_streams;
    MYFLT *amp_buffer_streams;
    MYFLT *dur_buffer_streams;
    MYFLT *end_buffer_streams;
    MYFLT *x_buffer_streams;
    MYFLT *y_buffer_streams;
    MYFLT *z_buffer_streams;
    MYFLT *cur_frequencies;
    MYFLT *cur_amplitudes;
    MYFLT *cur_durations;
    MYFLT *cur_xs;
    MYFLT *cur_ys;
    MYFLT *cur_zs;
    int octave;
    Py_ssize_t loop_start[128];
    Py_ssize_t loop_count[128];
    Py_ssize_t current_loop;
} MMLMain;

static void
MMLMain_consume(MMLMain *self, int i)
{
    long pos = 0;
    double duration = 0.0;

    if (self->count == self->num_events)
    {
        self->count = 0;
        self->end_buffer_streams[i + self->voice_count * self->dsp.bufsize] = 1.0;

        if (self->loop == 0)
        {
            self->buffer_streams[i + self->voice_count * self->dsp.bufsize] = 0.0;
            self->to_stop = 1;
            return;
        }

        if (self->pending != NULL)
        {
            Py_XDECREF(self->sequence);
            self->sequence = self->pending;
            self->num_events = PyList_Size(self->sequence);
            self->pending = NULL;
        }
    }

    PyObject *event = PyList_GetItem(self->sequence, self->count);

    self->count++;

    Py_ssize_t mpos = 0;
    Py_ssize_t pos1 = 0;
    Py_ssize_t pos2 = 0;

    // Handle random values from a set.
    PyObject *randSetToken = PyUnicode_FromString("?[");
    while (PyUnicode_Contains(event, randSetToken))
    {
        mpos = PyUnicode_Find(event, PyUnicode_FromString("?"), 0, PySequence_Size(event), 1);
        pos1 = PyUnicode_Find(event, PyUnicode_FromString("["), 0, PySequence_Size(event), 1);
        pos2 = PyUnicode_Find(event, PyUnicode_FromString("]"), 0, PySequence_Size(event), 1);
        PyObject *choices = PyUnicode_Split(PySequence_GetSlice(event, pos1 + 1, pos2), PyUnicode_FromString(","), -1);
        Py_ssize_t chsize = PyList_Size(choices);
        PyObject *chosen = PyList_GetItem(choices, (Py_ssize_t)(RANDOM_UNIFORM * chsize));
        PyObject *head = PySequence_GetSlice(event, 0, mpos);
        PyObject *tail = PySequence_GetSlice(event, pos2 + 1, PySequence_Size(event));
        event = PyUnicode_Concat(head, chosen);
        event = PyUnicode_Concat(event, tail);
    }
    Py_DECREF(randSetToken);

    // Handle random values from a range.
    PyObject *randRangeToken = PyUnicode_FromString("?{");
    while (PyUnicode_Contains(event, randRangeToken))
    {
        mpos = PyUnicode_Find(event, PyUnicode_FromString("?"), 0, PySequence_Size(event), 1);
        pos1 = PyUnicode_Find(event, PyUnicode_FromString("{"), 0, PySequence_Size(event), 1);
        pos2 = PyUnicode_Find(event, PyUnicode_FromString("}"), 0, PySequence_Size(event), 1);
        PyObject *bounds = PyUnicode_Split(PySequence_GetSlice(event, pos1 + 1, pos2), PyUnicode_FromString(","), -1);
        Py_ssize_t bsize = PyList_Size(bounds);
        MYFLT value = 0.0, low = 0.0, high = 1.0;

        if (bsize == 1)
        {
            if (PyUnicode_GET_LENGTH(PyList_GetItem(bounds, 0)) > 0)
            {
                high = (MYFLT)PyFloat_AsDouble(PyNumber_Float(PyList_GetItem(bounds, 0)));
                value = RANDOM_UNIFORM * high;
            }
            else
            {
                value = RANDOM_UNIFORM;
            }
        }
        else if (bsize >= 2)
        {
            low = PyFloat_AsDouble(PyNumber_Float(PyList_GetItem(bounds, 0)));
            high = PyFloat_AsDouble(PyNumber_Float(PyList_GetItem(bounds, 1)));
            value = RANDOM_UNIFORM * (high - low) + low;
        }

        char *temp = PyOS_double_to_string(value, 'f', 6, 0, NULL);
        if (temp == NULL)
        {
            Py_DECREF(randRangeToken);
            PyErr_Print();
            return;
        }
        PyObject *val = PyUnicode_FromString(temp);
        PyMem_Free(temp);
        if (val == NULL)
        {
            Py_DECREF(randRangeToken);
            PyErr_Print();
            return;
        }
        PyObject *head = PySequence_GetSlice(event, 0, mpos);
        PyObject *tail = PySequence_GetSlice(event, pos2 + 1, PySequence_Size(event));
        event = PyUnicode_Concat(head, val);
        event = PyUnicode_Concat(event, tail);
    }
    Py_DECREF(randRangeToken);

    Py_ssize_t eventSize = PySequence_Size(event);

    PyObject *first = PySequence_GetItem(event, 0);
    PyObject *openBarToken = PyUnicode_FromString("|:");
    PyObject *closeBarToken = PyUnicode_FromString(":|");
    PyObject *plusToken = PyUnicode_FromString("+");
    PyObject *minusToken = PyUnicode_FromString("-");

    PyObject *second = NULL;
    PyObject *eventTwoFirstChars = NULL;
    if (eventSize >= 2)
    {
        second = PySequence_GetItem(event, 1);
        eventTwoFirstChars = PySequence_GetSlice(event, 0, 2);
    }

    // Octave
    if (PyUnicode_Compare(first, PyUnicode_FromString("o")) == 0)
    {
        if (PyUnicode_Compare(second, plusToken) == 0)
        {
            if (eventSize > 2)
            {
                self->octave += 12 * PyLong_AsLong(PyLong_FromUnicodeObject(PySequence_GetItem(event, 2), 10));
            }
            else
            {
                self->octave += 12;
            }
        }
        else if (PyUnicode_Compare(second, minusToken) == 0)
        {
            if (eventSize > 2)
            {
                self->octave -= 12 * PyLong_AsLong(PyLong_FromUnicodeObject(PySequence_GetItem(event, 2), 10));
            }
            else
            {
                self->octave -= 12;
            }
        }
        else
        {
            PyObject *octaveValue = PySequence_GetItem(event, 1);
            PyObject *octaveValueAsLong = PyLong_FromUnicodeObject(octaveValue, 10);
            self->octave = 12 * PyLong_AsLong(octaveValueAsLong);
            Py_DECREF(octaveValue);
            Py_DECREF(octaveValueAsLong);
        }

        MMLMain_consume(self, i);
    }
    // tempo
    else if (PyUnicode_Compare(first, PyUnicode_FromString("t")) == 0)
    {
        if (PyUnicode_Compare(second, plusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentTempoValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentTempoValueAsFloat = PyNumber_Float(currentTempoValue);
                self->current_tempo += PyFloat_AsDouble(currentTempoValueAsFloat);
                Py_DECREF(currentTempoValue);
                Py_DECREF(currentTempoValueAsFloat);
            }
            else
            {
                self->current_tempo += 1.0;
            }
        }
        else if (PyUnicode_Compare(second, minusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentTempoValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentTempoValueAsFloat = PyNumber_Float(currentTempoValue);
                self->current_tempo -= PyFloat_AsDouble(currentTempoValueAsFloat);
                Py_DECREF(currentTempoValue);
                Py_DECREF(currentTempoValueAsFloat);
            }
            else
            {
                self->current_tempo -= 1.0;
            }
        }
        else
        {
            PyObject *tempoValue = PySequence_GetSlice(event, 1, eventSize);
            PyObject *tempoValueAsFloat = PyNumber_Float(tempoValue);
            self->current_tempo = PyFloat_AsDouble(tempoValueAsFloat);
            Py_DECREF(tempoValue);
            Py_DECREF(tempoValueAsFloat);
        }

        self->dur_of_whole = 4 * 60.0 / self->current_tempo;
        self->default_duration = self->dur_of_whole * MML_DURATIONS[1] /  self->current_divider;
        MMLMain_consume(self, i);
    }
    // volume
    else if (PyUnicode_Compare(first, PyUnicode_FromString("v")) == 0)
    {
        if (PyUnicode_Compare(second, plusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentVolumeUpValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentVolumeUpValueAsLong = PyLong_FromUnicodeObject(currentVolumeUpValue, 10);
                self->current_volume += PyLong_AsLong(currentVolumeUpValueAsLong);
                Py_DECREF(currentVolumeUpValue);
                Py_DECREF(currentVolumeUpValueAsLong);
            }
            else
            {
                self->current_volume++;
            }
        }
        else if (PyUnicode_Compare(second, minusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentVolumeDownValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentVolumeDownValueAsLong = PyLong_FromUnicodeObject(currentVolumeDownValue, 10);
                self->current_volume -= PyLong_AsLong(currentVolumeDownValueAsLong);
                Py_DECREF(currentVolumeDownValue);
                Py_DECREF(currentVolumeDownValueAsLong);
            }
            else
            {
                self->current_volume--;
            }
        }
        else
        {
            PyObject *currentVolumeValue = PySequence_GetSlice(event, 1, eventSize);
            PyObject *currentVolumeValueAsLong = PyLong_FromUnicodeObject(currentVolumeValue, 10);
            self->current_volume = PyLong_AsLong(currentVolumeValueAsLong);
            Py_DECREF(currentVolumeValue);
            Py_DECREF(currentVolumeValueAsLong);
        }

        self->current_volume = self->current_volume < 0 ? 0 : self->current_volume > 100 ? 100 : self->current_volume;
        self->current_amplitude = MML_VOLUMES[self->current_volume];
        MMLMain_consume(self, i);
    }
    // divider
    else if (PyUnicode_Compare(first, PyUnicode_FromString("/")) == 0)
    {
        PyObject *currentDividerValue = PySequence_GetSlice(event, 1, eventSize);
        PyObject *currentDividerValueAsLong = PyLong_FromUnicodeObject(currentDividerValue, 10);
        self->current_divider = (MYFLT)PyLong_AsLong(currentDividerValueAsLong);
        Py_DECREF(currentDividerValue);
        Py_DECREF(currentDividerValueAsLong);
        MMLMain_consume(self, i);
    }
    // x
    else if (PyUnicode_Compare(first, PyUnicode_FromString("x")) == 0)
    {
        if (PyUnicode_Compare(second, plusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentXUpValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentXUpValueAsFloat = PyNumber_Float(currentXUpValue);
                self->current_x += (MYFLT)PyFloat_AsDouble(currentXUpValueAsFloat);
                Py_DECREF(currentXUpValue);
                Py_DECREF(currentXUpValueAsFloat);
            }
            else
            {
                self->current_x += 0.01;
            }
        }
        else if (PyUnicode_Compare(second, minusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentXDownValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentXDownValueAsFloat = PyNumber_Float(currentXDownValue);
                self->current_x -= (MYFLT)PyFloat_AsDouble(currentXDownValueAsFloat);
                Py_DECREF(currentXDownValue);
                Py_DECREF(currentXDownValueAsFloat);
            }
            else
            {
                self->current_x -= 0.01;
            }
        }
        else
        {
            PyObject *currentXValue = PySequence_GetSlice(event, 1, eventSize);
            PyObject *currentXValueAsFloat = PyNumber_Float(currentXValue);
            self->current_x = (MYFLT)PyFloat_AsDouble(currentXValueAsFloat);
            Py_DECREF(currentXValue);
            Py_DECREF(currentXValueAsFloat);
        }

        MMLMain_consume(self, i);
    }
    // y
    else if (PyUnicode_Compare(first, PyUnicode_FromString("y")) == 0)
    {
        if (PyUnicode_Compare(second, plusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentYUpValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentYUpValueAsFloat = PyNumber_Float(currentYUpValue);
                self->current_y += (MYFLT)PyFloat_AsDouble(currentYUpValueAsFloat);
                Py_DECREF(currentYUpValue);
                Py_DECREF(currentYUpValueAsFloat);
            }
            else
            {
                self->current_y += 0.01;
            }
        }
        else if (PyUnicode_Compare(second, minusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentYDownValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentYDownValueAsFloat = PyNumber_Float(currentYDownValue);
                self->current_y -= (MYFLT)PyFloat_AsDouble(currentYDownValueAsFloat);
                Py_DECREF(currentYDownValue);
                Py_DECREF(currentYDownValueAsFloat);
            }
            else
            {
                self->current_y -= 0.01;
            }
        }
        else
        {
            PyObject *currentYValue = PySequence_GetSlice(event, 1, eventSize);
            PyObject *currentYValueAsFloat = PyNumber_Float(currentYValue);
            self->current_y = (MYFLT)PyFloat_AsDouble(currentYValueAsFloat);
            Py_DECREF(currentYValue);
            Py_DECREF(currentYValueAsFloat);
        }

        MMLMain_consume(self, i);
    }
    // z
    else if (PyUnicode_Compare(first, PyUnicode_FromString("z")) == 0)
    {
        if (PyUnicode_Compare(second, plusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentZUpValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentZUpValueAsFloat = PyNumber_Float(currentZUpValue);
                self->current_z += (MYFLT)PyFloat_AsDouble(currentZUpValueAsFloat);
                Py_DECREF(currentZUpValue);
                Py_DECREF(currentZUpValueAsFloat);
            }
            else
            {
                self->current_z += 0.01;
            }
        }
        else if (PyUnicode_Compare(second, minusToken) == 0)
        {
            if (eventSize > 2)
            {
                PyObject *currentZDownValue = PySequence_GetSlice(event, 2, eventSize);
                PyObject *currentZDownValueAsFloat = PyNumber_Float(currentZDownValue);
                self->current_z -= (MYFLT)PyFloat_AsDouble(currentZDownValueAsFloat);
                Py_DECREF(currentZDownValue);
                Py_DECREF(currentZDownValueAsFloat);
            }
            else
            {
                self->current_z -= 0.01;
            }
        }
        else
        {
            PyObject *currentZValue = PySequence_GetSlice(event, 1, eventSize);
            PyObject *currentZValueAsFloat = PyNumber_Float(currentZValue);
            self->current_z = (MYFLT)PyFloat_AsDouble(currentZValueAsFloat);
            Py_DECREF(currentZValue);
            Py_DECREF(currentZValueAsFloat);
        }

        MMLMain_consume(self, i);
    }
    // Opening repeat bar
    else if (PyUnicode_Compare(event, openBarToken) == 0)
    {
        self->current_loop++;
        self->loop_start[self->current_loop] = self->count;
        self->loop_count[self->current_loop] = 0;
        MMLMain_consume(self, i);
    }
    // Closing repeat bar
    else if (eventSize >= 2 && PyUnicode_Compare(eventTwoFirstChars, closeBarToken) == 0)
    {
        int repeats;

        if (eventSize == 2)
        {
            repeats = 2;
        }
        else
        {
            PyObject *repeatsValue = PySequence_GetSlice(event, 2, eventSize);
            repeats = PyLong_AsLong(PyLong_FromUnicodeObject(repeatsValue, 10));
            Py_DECREF(repeatsValue);
        }

        self->loop_count[self->current_loop]++;

        if (self->loop_count[self->current_loop] < repeats)
        {
            self->count = self->loop_start[self->current_loop];
        }
        else
        {
            self->current_loop--;
        }

        MMLMain_consume(self, i);
    }
    // rest
    else if (PyUnicode_Compare(first, PyUnicode_FromString("r")) == 0)
    {
        if (self->current_duration == -1)
        {
            duration = self->default_duration;
        }
        else
        {
            duration = self->dur_of_whole * MML_DURATIONS[self->current_duration_code] / self->current_divider;
        }

        if (eventSize > 1)
        {
            pos = PyLong_AsLong(PyLong_FromUnicodeObject(PySequence_GetItem(event, 1), 10));
            pos = pos < 0 ? 0 : pos > 9 ? 9 : pos;
            self->current_duration_code = pos;
            duration = self->dur_of_whole * MML_DURATIONS[pos] / self->current_divider;
        }

        self->current_duration = duration;
        self->cur_amplitudes[self->voice_count] = 0.0;
        self->cur_durations[self->voice_count] = (MYFLT)duration;
        self->cur_xs[self->voice_count] = self->current_x;
        self->cur_ys[self->voice_count] = self->current_y;
        self->cur_zs[self->voice_count] = self->current_z;
        self->voice_count++;

        if (self->voice_count >= self->poly)
        {
            self->voice_count = 0;
        }
    }
    // note event.
    else if (PyDict_Contains(self->pitches, first))
    {
        if (self->current_duration == -1)
        {
            duration = self->default_duration;
        }
        else
        {
            duration = self->dur_of_whole * MML_DURATIONS[self->current_duration_code] / self->current_divider;
        }

        long pitch = PyLong_AsLong(PyDict_GetItem(self->pitches, first)) + self->octave;

        if (eventSize > 2)
        {
            if (PyUnicode_Compare(second, plusToken) == 0)
            {
                pitch += 1;
            }
            else if (PyUnicode_Compare(second, minusToken) == 0)
            {
                pitch -= 1;
            }

            pos = PyLong_AsLong(PyLong_FromUnicodeObject(PySequence_GetItem(event, 2), 10));
            pos = pos < 0 ? 0 : pos > 9 ? 9 : pos;
            self->current_duration_code = pos;
            duration = self->dur_of_whole * MML_DURATIONS[pos] / self->current_divider;
        }
        else if (eventSize > 1)
        {
            if (PyUnicode_Compare(second, plusToken) == 0)
            {
                pitch += 1;
            }
            else if (PyUnicode_Compare(second, minusToken) == 0)
            {
                pitch -= 1;
            }
            else
            {
                PyObject *posValueAsLong = PyLong_FromUnicodeObject(second, 10);
                pos = PyLong_AsLong(posValueAsLong);
                Py_DECREF(posValueAsLong);
                pos = pos < 0 ? 0 : pos > 9 ? 9 : pos;
                self->current_duration_code = pos;
                duration = self->dur_of_whole * MML_DURATIONS[pos] / self->current_divider;
            }
        }

        self->current_duration = duration;
        self->cur_frequencies[self->voice_count] = 440.0 * MYPOW(2.0, (pitch - 69) / 12.0);
        self->cur_amplitudes[self->voice_count] = self->current_amplitude;
        self->cur_durations[self->voice_count] = (MYFLT)duration;
        self->cur_xs[self->voice_count] = self->current_x;
        self->cur_ys[self->voice_count] = self->current_y;
        self->cur_zs[self->voice_count] = self->current_z;
        self->voice_count++;

        if (self->voice_count >= self->poly)
        {
            self->voice_count = 0;
        }
    }

    Py_DECREF(first);
    Py_DECREF(openBarToken);
    Py_DECREF(closeBarToken);
    Py_DECREF(plusToken);
    Py_DECREF(minusToken);
    if (eventSize >= 2)
    {
        Py_DECREF(second);
        Py_DECREF(eventTwoFirstChars);
    }
}

static void
MMLMain_generate(MMLMain *self)
{
    int i, j;

    for (i = 0; i < (self->poly * self->dsp.bufsize); i++)
    {
        self->buffer_streams[i] = self->end_buffer_streams[i] = 0.0;
    }

    if (self->num_events == 0)
    {
        return;
    }

    if (self->to_stop)
    {
        PYO_CALL_METHOD(self, "stop", NULL);
        self->to_stop = 0;
        return;
    }

    if (self->current_duration == -1.0)
    {
        self->buffer_streams[self->voice_count * self->dsp.bufsize] = 1.0;
        MMLMain_consume(self, 0);
    }

    for (i = 0; i < self->dsp.bufsize; i++)
    {
        if (self->current_time >= self->current_duration && self->to_stop == 0)
        {
            self->current_time -= self->current_duration;
            self->buffer_streams[i + self->voice_count * self->dsp.bufsize] = 1.0;
            MMLMain_consume(self, i);
        }

        if (self->to_stop == 0)
        {
            for (j = 0; j < self->poly; j++)
            {
                self->fre_buffer_streams[i + j * self->dsp.bufsize] = self->cur_frequencies[j];
                self->dur_buffer_streams[i + j * self->dsp.bufsize] = self->cur_durations[j];
                self->amp_buffer_streams[i + j * self->dsp.bufsize] = self->cur_amplitudes[j];
                self->x_buffer_streams[i + j * self->dsp.bufsize] = self->cur_xs[j];
                self->y_buffer_streams[i + j * self->dsp.bufsize] = self->cur_ys[j];
                self->z_buffer_streams[i + j * self->dsp.bufsize] = self->cur_zs[j];
            }
        }

        self->current_time += self->sample_to_sec;
    }
}



static void MMLMain_compute_next_data_frame(MMLMain *self)
{
    MMLMain_generate(self);
}

/* Detach scheduling before freeing interpreter-owned resources. */
static int MMLMain_traverse(MMLMain *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->sequence);
    Py_VISIT(self->pending);
    Py_VISIT(self->pitches);

    return 0;
}

static int MMLMain_clear(MMLMain *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    PyMem_Free(self->current_values);
    self->current_values = NULL;
    asig_multi_output_destroy(&self->dsp);
    Py_CLEAR(self->sequence);
    Py_CLEAR(self->pending);
    Py_CLEAR(self->pitches);
    Py_CLEAR(self->server);

    return 0;
}

static void MMLMain_dealloc(MMLMain *self)
{
    pyo_GC_UNTRACK(self);
    MMLMain_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MMLMain_getServer(MMLMain *self)
{
    GET_SERVER
}

static PyObject * MMLMain_getStream(MMLMain *self)
{
    GET_STREAM
}

static PyObject * MMLMain_play(MMLMain *self, PyObject *args, PyObject *kwds)
{
    self->voice_count = 0;

    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.stream,
        self->dsp.sr,
        self->dsp.bufsize,
        args,
        kwds,
        0
    );
}

static PyObject * MMLMain_stop(MMLMain *self, PyObject *args, PyObject *kwds)
{

    return Asig_StopStream(&self->dsp.stream, self->dsp.sr, self->dsp.bufsize, args, kwds);
}



static PyObject * MMLMain_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    int loop = 0, poly = 1, update_at_end = 0;
    /* Existing sequencer constructor keyword order. */
    static char *keywords[] = {"loop", "poly", "updateAtEnd", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|iii", keywords, &loop, &poly, &update_at_end))
    {
        return NULL;
    }

    if (poly < 1)
    {
        PyErr_SetString(PyExc_ValueError, "MML polyphony must be positive.");
        return NULL;
    }

    MMLMain *self = (MMLMain *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (frames < 1 || poly > INT_MAX / frames || (size_t)poly > SIZE_MAX / (6 * sizeof(MYFLT)))
    {
        PyErr_SetString(PyExc_ValueError, "MML dimensions are not representable.");
        Py_DECREF(self);
        return NULL;
    }

    if (host_error(
        asig_multi_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            frames,
            (size_t)poly * 8,
            NULL,
            NULL,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->pitches = Py_BuildValue(
        "{s:i,s:i,s:i,s:i,s:i,s:i,s:i}",
        "c",
        0,
        "d",
        2,
        "e",
        4,
        "f",
        5,
        "g",
        7,
        "a",
        9,
        "b",
        11
    );
    self->current_values = PyMem_Calloc((size_t)poly * 6, sizeof(MYFLT));
    if (!self->pitches || !self->current_values)
    {
        PyErr_NoMemory();
        Py_DECREF(self);
        return NULL;
    }

    self->pending = NULL;
    self->to_stop = 0;
    self->dur_of_whole = 2.0;
    self->voice_count = 0;
    self->octave = 60;
    self->loop = 0;
    self->update_at_end = 0;
    self->num_events = 0;
    self->count = 0;
    self->sample_to_sec = 1.0 / self->dsp.sr;
    self->current_duration = -1.0;
    self->current_duration_code = 1;
    self->current_time = 0.0;
    self->current_tempo = 120.0;
    self->current_volume = 50;
    self->current_amplitude = 0.125;
    self->current_divider = 1.0;
    self->dur_of_whole = 4 * 60.0 / self->current_tempo;
    self->default_duration = self->dur_of_whole * MML_DURATIONS[self->current_duration_code] /  self->current_divider;

    self->loop = loop;
    self->poly = poly;
    self->update_at_end = update_at_end;
    self->buffer_streams = self->dsp.samples + (size_t)0 * poly * frames;
    self->fre_buffer_streams = self->dsp.samples + (size_t)1 * poly * frames;
    self->amp_buffer_streams = self->dsp.samples + (size_t)2 * poly * frames;
    self->dur_buffer_streams = self->dsp.samples + (size_t)3 * poly * frames;
    self->end_buffer_streams = self->dsp.samples + (size_t)4 * poly * frames;
    self->x_buffer_streams = self->dsp.samples + (size_t)5 * poly * frames;
    self->y_buffer_streams = self->dsp.samples + (size_t)6 * poly * frames;
    self->z_buffer_streams = self->dsp.samples + (size_t)7 * poly * frames;
    self->cur_frequencies = self->current_values + (size_t)0 * poly;
    self->cur_amplitudes = self->current_values + (size_t)1 * poly;
    self->cur_durations = self->current_values + (size_t)2 * poly;
    self->cur_xs = self->current_values + (size_t)3 * poly;
    self->cur_ys = self->current_values + (size_t)4 * poly;
    self->cur_zs = self->current_values + (size_t)5 * poly;
    int i;
    self->current_loop = 0;

    for (i = 0; i < 128; i++)
    {
        self->loop_start[i] = self->loop_count[i] = 0;
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MMLMain_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}


;
;

;
;

/* Token parsing remains in pyo; reject invalid event object types before publishing them. */
static int MMLMain_validate_sequence(PyObject *sequence)
{
    if (!PyList_Check(sequence))
    {
        PyErr_SetString(PyExc_TypeError, "MML events must be a list of strings.");
        return -1;
    }

    for (Py_ssize_t i = 0; i < PyList_GET_SIZE(sequence); i++)
    {
        if (!PyUnicode_Check(PyList_GET_ITEM(sequence, i)))
        {
            PyErr_SetString(PyExc_TypeError, "MML events must be strings.");
            return -1;
        }
    }

    return 0;
}

static PyObject * MMLMain_setSequence(MMLMain *self, PyObject *arg)
{
    if (!self->dsp.samples)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot edit a detached MML producer.");
        return NULL;
    }

    if (MMLMain_validate_sequence(arg) < 0)
    {
        return NULL;
    }

    PyObject *replacement = Py_NewRef(arg);
    self->num_events = PyList_GET_SIZE(replacement);
    Py_XSETREF(self->sequence, replacement);
    Py_RETURN_NONE;
}


static PyObject * MMLMain_setPending(MMLMain *self, PyObject *arg)
{
    if (!self->dsp.samples)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot edit a detached MML producer.");
        return NULL;
    }

    if (MMLMain_validate_sequence(arg) < 0)
    {
        return NULL;
    }

    PyObject *replacement = Py_NewRef(arg);
    Py_XSETREF(self->pending, replacement);
    Py_RETURN_NONE;
}


static PyObject * MMLMain_update(MMLMain *self, PyObject *arg)
{
    if (!self->dsp.samples)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot edit a detached MML producer.");
        return NULL;
    }

    if (MMLMain_validate_sequence(arg) < 0)
    {
        return NULL;
    }

    if (self->update_at_end && self->num_events != 0)
    {
        return MMLMain_setPending(self, arg);
    }

    PyObject *result = MMLMain_setSequence(self, arg);
    if (result)
    {
        self->count = 0;
        self->current_duration = -1.0;
    }

    return result;
}


static PyObject * MMLMain_get_sequence(MMLMain *self, void *closure)
{
    (void)closure;

    return self->sequence ? Py_NewRef(self->sequence) : Py_NewRef(Py_None);
}

static int MMLMain_set_sequence(MMLMain *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete MML sequence.");
        return -1;
    }

    PyObject *result = MMLMain_setSequence(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

/* Checked Python event-list connection. */
static PyGetSetDef MMLMain_getset[] =
{
    {"sequence", (getter)MMLMain_get_sequence, (setter)MMLMain_set_sequence, NULL, NULL},
    {NULL}
};

static PyMemberDef MMLMain_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MMLMain, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MMLMain, stream), READONLY, "Stream object."},
    {NULL}  /* Sentinel */
};

static PyMethodDef MMLMain_methods[] =
{
    {"getServer", (PyCFunction)MMLMain_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MMLMain_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MMLMain_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)MMLMain_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setPending", (PyCFunction)MMLMain_setPending, METH_O, "Sets a new sequence of events."},
    {"setSequence", (PyCFunction)MMLMain_setSequence, METH_O, "Sets a new sequence of events."},
    {"update", (PyCFunction)MMLMain_update, METH_O, "Sets a new sequence of events."},
    {NULL}  /* Sentinel */
};

static PyType_Slot MMLMainType_slots[] = {
    {Py_tp_dealloc, MMLMain_dealloc},
    {Py_tp_doc, "MMLMain objects. Read a MML sequence."},
    {Py_tp_traverse, MMLMain_traverse},
    {Py_tp_clear, MMLMain_clear},
    {Py_tp_methods, MMLMain_methods},
    {Py_tp_members, MMLMain_members},
    {Py_tp_getset, MMLMain_getset},
    {Py_tp_new, MMLMain_new},
    {0, NULL}
};

static PyType_Spec MMLMainType_spec =
{
    "_pyo.MMLMain_base",
    sizeof(MMLMain),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MMLMainType_slots
};

PyTypeObject *
PyoCreateMMLMainType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MMLMainType_spec, NULL);
}

/************************************************************************************************/
/* MML streamer object per channel */
/************************************************************************************************/
/* Retained producer plus independently scheduled native component view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} MML;

static void MML_compute_next_data_frame(MML *self)
{
    asig_output_process(&self->dsp);
}

static int MML_traverse(MML *self, visitproc visit, void *arg)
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

static int MML_clear(MML *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void MML_dealloc(MML *self)
{
    pyo_GC_UNTRACK(self);
    MML_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MML_getServer(MML *self)
{
    GET_SERVER
}

static PyObject * MML_getStream(MML *self)
{
    GET_STREAM
}

static PyObject * MML_play(MML *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MML_out(MML *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MML_stop(MML *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MML_setMul(MML *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MML_setAdd(MML *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MML_setSub(MML *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MML_setDiv(MML *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MML_multiply(MML *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MML_add(MML *self, PyObject *arg)
{
    ADD
}

static PyObject * MML_sub(MML *self, PyObject *arg)
{
    SUB
}

static PyObject * MML_div(MML *self, PyObject *arg)
{
    DIV
}

static PyObject * MML_inplace_multiply(MML *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MML_inplace_add(MML *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MML_inplace_sub(MML *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MML_inplace_div(MML *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MML_get_mul(MML *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MML_set_mul(MML *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MML_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MML_get_add(MML *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MML_set_add(MML *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MML_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MML_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing component constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MMLMAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized MMLMain producer.");
        return NULL;
    }

    MMLMain *source = (MMLMain *)producer;
    if (channel < 0 || channel >= source->poly)
    {
        PyErr_SetString(PyExc_ValueError, "Interpreter component channel is out of range.");
        return NULL;
    }

    const asig_stream *raw = asig_multi_output_get_output(&source->dsp, (size_t)channel + (size_t)0 * source->poly);
    MML *self = (MML *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (host_error(
        asig_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            raw,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MML_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native arithmetic properties. */
static PyGetSetDef MML_getset[] =
{
    {"mul", (getter)MML_get_mul, (setter)MML_set_mul, NULL, NULL},
    {"add", (getter)MML_get_add, (setter)MML_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MML_members. */
static PyMemberDef MML_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MML, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MML, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MML_methods. */
static PyMethodDef MML_methods[] =
{
    {"getServer", (PyCFunction)MML_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MML_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MML_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)MML_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)MML_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)MML_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MML_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MML_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MML_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLType_slots. */
static PyType_Slot MMLType_slots[] = {
    {Py_tp_dealloc, MML_dealloc},
    {Py_tp_doc, "MML objects. Reads a channel from a MMLMain."},
    {Py_tp_traverse, MML_traverse},
    {Py_tp_clear, MML_clear},
    {Py_tp_methods, MML_methods},
    {Py_tp_members, MML_members},
    {Py_tp_getset, MML_getset},
    {Py_tp_new, MML_new},
    {Py_nb_add, MML_add},
    {Py_nb_subtract, MML_sub},
    {Py_nb_multiply, MML_multiply},
    {Py_nb_true_divide, MML_div},
    {Py_nb_inplace_add, MML_inplace_add},
    {Py_nb_inplace_subtract, MML_inplace_sub},
    {Py_nb_inplace_multiply, MML_inplace_multiply},
    {Py_nb_inplace_true_divide, MML_inplace_div},
    {0, NULL}
};

/* Python type metadata for MMLType_spec. */
static PyType_Spec MMLType_spec =
{
    "_pyo.MML_base",
    sizeof(MML),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MMLType_slots
};

PyTypeObject * PyoCreateMMLType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MMLType_spec, NULL);
}

/* Retained producer plus independently scheduled native component view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} MMLFreqStream;

static void MMLFreqStream_compute_next_data_frame(MMLFreqStream *self)
{
    asig_output_process(&self->dsp);
}

static int MMLFreqStream_traverse(MMLFreqStream *self, visitproc visit, void *arg)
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

static int MMLFreqStream_clear(MMLFreqStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void MMLFreqStream_dealloc(MMLFreqStream *self)
{
    pyo_GC_UNTRACK(self);
    MMLFreqStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MMLFreqStream_getServer(MMLFreqStream *self)
{
    GET_SERVER
}

static PyObject * MMLFreqStream_getStream(MMLFreqStream *self)
{
    GET_STREAM
}

static PyObject * MMLFreqStream_play(MMLFreqStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MMLFreqStream_out(MMLFreqStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MMLFreqStream_stop(MMLFreqStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MMLFreqStream_setMul(MMLFreqStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLFreqStream_setAdd(MMLFreqStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLFreqStream_setSub(MMLFreqStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLFreqStream_setDiv(MMLFreqStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLFreqStream_multiply(MMLFreqStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MMLFreqStream_add(MMLFreqStream *self, PyObject *arg)
{
    ADD
}

static PyObject * MMLFreqStream_sub(MMLFreqStream *self, PyObject *arg)
{
    SUB
}

static PyObject * MMLFreqStream_div(MMLFreqStream *self, PyObject *arg)
{
    DIV
}

static PyObject * MMLFreqStream_inplace_multiply(MMLFreqStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MMLFreqStream_inplace_add(MMLFreqStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MMLFreqStream_inplace_sub(MMLFreqStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MMLFreqStream_inplace_div(MMLFreqStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MMLFreqStream_get_mul(MMLFreqStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MMLFreqStream_set_mul(MMLFreqStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLFreqStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLFreqStream_get_add(MMLFreqStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MMLFreqStream_set_add(MMLFreqStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLFreqStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLFreqStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing component constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MMLMAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized MMLMain producer.");
        return NULL;
    }

    MMLMain *source = (MMLMain *)producer;
    if (channel < 0 || channel >= source->poly)
    {
        PyErr_SetString(PyExc_ValueError, "Interpreter component channel is out of range.");
        return NULL;
    }

    const asig_stream *raw = asig_multi_output_get_output(&source->dsp, (size_t)channel + (size_t)1 * source->poly);
    MMLFreqStream *self = (MMLFreqStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (host_error(
        asig_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            raw,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MMLFreqStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native arithmetic properties. */
static PyGetSetDef MMLFreqStream_getset[] =
{
    {"mul", (getter)MMLFreqStream_get_mul, (setter)MMLFreqStream_set_mul, NULL, NULL},
    {"add", (getter)MMLFreqStream_get_add, (setter)MMLFreqStream_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MMLFreqStream_members. */
static PyMemberDef MMLFreqStream_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MMLFreqStream, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MMLFreqStream, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLFreqStream_methods. */
static PyMethodDef MMLFreqStream_methods[] =
{
    {"getServer", (PyCFunction)MMLFreqStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MMLFreqStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MMLFreqStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)MMLFreqStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)MMLFreqStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)MMLFreqStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MMLFreqStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MMLFreqStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MMLFreqStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLFreqStreamType_slots. */
static PyType_Slot MMLFreqStreamType_slots[] = {
    {Py_tp_dealloc, MMLFreqStream_dealloc},
    {Py_tp_doc, "MMLFreqStream objects. Reads the current Freq from a MMLMain object."},
    {Py_tp_traverse, MMLFreqStream_traverse},
    {Py_tp_clear, MMLFreqStream_clear},
    {Py_tp_methods, MMLFreqStream_methods},
    {Py_tp_members, MMLFreqStream_members},
    {Py_tp_getset, MMLFreqStream_getset},
    {Py_tp_new, MMLFreqStream_new},
    {Py_nb_add, MMLFreqStream_add},
    {Py_nb_subtract, MMLFreqStream_sub},
    {Py_nb_multiply, MMLFreqStream_multiply},
    {Py_nb_true_divide, MMLFreqStream_div},
    {Py_nb_inplace_add, MMLFreqStream_inplace_add},
    {Py_nb_inplace_subtract, MMLFreqStream_inplace_sub},
    {Py_nb_inplace_multiply, MMLFreqStream_inplace_multiply},
    {Py_nb_inplace_true_divide, MMLFreqStream_inplace_div},
    {0, NULL}
};

/* Python type metadata for MMLFreqStreamType_spec. */
static PyType_Spec MMLFreqStreamType_spec =
{
    "_pyo.MMLFreqStream_base",
    sizeof(MMLFreqStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MMLFreqStreamType_slots
};

PyTypeObject * PyoCreateMMLFreqStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MMLFreqStreamType_spec, NULL);
}

/* Retained producer plus independently scheduled native component view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} MMLAmpStream;

static void MMLAmpStream_compute_next_data_frame(MMLAmpStream *self)
{
    asig_output_process(&self->dsp);
}

static int MMLAmpStream_traverse(MMLAmpStream *self, visitproc visit, void *arg)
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

static int MMLAmpStream_clear(MMLAmpStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void MMLAmpStream_dealloc(MMLAmpStream *self)
{
    pyo_GC_UNTRACK(self);
    MMLAmpStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MMLAmpStream_getServer(MMLAmpStream *self)
{
    GET_SERVER
}

static PyObject * MMLAmpStream_getStream(MMLAmpStream *self)
{
    GET_STREAM
}

static PyObject * MMLAmpStream_play(MMLAmpStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MMLAmpStream_out(MMLAmpStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MMLAmpStream_stop(MMLAmpStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MMLAmpStream_setMul(MMLAmpStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLAmpStream_setAdd(MMLAmpStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLAmpStream_setSub(MMLAmpStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLAmpStream_setDiv(MMLAmpStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLAmpStream_multiply(MMLAmpStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MMLAmpStream_add(MMLAmpStream *self, PyObject *arg)
{
    ADD
}

static PyObject * MMLAmpStream_sub(MMLAmpStream *self, PyObject *arg)
{
    SUB
}

static PyObject * MMLAmpStream_div(MMLAmpStream *self, PyObject *arg)
{
    DIV
}

static PyObject * MMLAmpStream_inplace_multiply(MMLAmpStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MMLAmpStream_inplace_add(MMLAmpStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MMLAmpStream_inplace_sub(MMLAmpStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MMLAmpStream_inplace_div(MMLAmpStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MMLAmpStream_get_mul(MMLAmpStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MMLAmpStream_set_mul(MMLAmpStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLAmpStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLAmpStream_get_add(MMLAmpStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MMLAmpStream_set_add(MMLAmpStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLAmpStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLAmpStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing component constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MMLMAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized MMLMain producer.");
        return NULL;
    }

    MMLMain *source = (MMLMain *)producer;
    if (channel < 0 || channel >= source->poly)
    {
        PyErr_SetString(PyExc_ValueError, "Interpreter component channel is out of range.");
        return NULL;
    }

    const asig_stream *raw = asig_multi_output_get_output(&source->dsp, (size_t)channel + (size_t)2 * source->poly);
    MMLAmpStream *self = (MMLAmpStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (host_error(
        asig_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            raw,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MMLAmpStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native arithmetic properties. */
static PyGetSetDef MMLAmpStream_getset[] =
{
    {"mul", (getter)MMLAmpStream_get_mul, (setter)MMLAmpStream_set_mul, NULL, NULL},
    {"add", (getter)MMLAmpStream_get_add, (setter)MMLAmpStream_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MMLAmpStream_members. */
static PyMemberDef MMLAmpStream_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MMLAmpStream, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MMLAmpStream, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLAmpStream_methods. */
static PyMethodDef MMLAmpStream_methods[] =
{
    {"getServer", (PyCFunction)MMLAmpStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MMLAmpStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MMLAmpStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)MMLAmpStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)MMLAmpStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)MMLAmpStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MMLAmpStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MMLAmpStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MMLAmpStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLAmpStreamType_slots. */
static PyType_Slot MMLAmpStreamType_slots[] = {
    {Py_tp_dealloc, MMLAmpStream_dealloc},
    {Py_tp_doc, "MMLAmpStream objects. Reads a amplitude channel from a MMLMain object."},
    {Py_tp_traverse, MMLAmpStream_traverse},
    {Py_tp_clear, MMLAmpStream_clear},
    {Py_tp_methods, MMLAmpStream_methods},
    {Py_tp_members, MMLAmpStream_members},
    {Py_tp_getset, MMLAmpStream_getset},
    {Py_tp_new, MMLAmpStream_new},
    {Py_nb_add, MMLAmpStream_add},
    {Py_nb_subtract, MMLAmpStream_sub},
    {Py_nb_multiply, MMLAmpStream_multiply},
    {Py_nb_true_divide, MMLAmpStream_div},
    {Py_nb_inplace_add, MMLAmpStream_inplace_add},
    {Py_nb_inplace_subtract, MMLAmpStream_inplace_sub},
    {Py_nb_inplace_multiply, MMLAmpStream_inplace_multiply},
    {Py_nb_inplace_true_divide, MMLAmpStream_inplace_div},
    {0, NULL}
};

/* Python type metadata for MMLAmpStreamType_spec. */
static PyType_Spec MMLAmpStreamType_spec =
{
    "_pyo.MMLAmpStream_base",
    sizeof(MMLAmpStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MMLAmpStreamType_slots
};

PyTypeObject * PyoCreateMMLAmpStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MMLAmpStreamType_spec, NULL);
}

/* Retained producer plus independently scheduled native component view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} MMLDurStream;

static void MMLDurStream_compute_next_data_frame(MMLDurStream *self)
{
    asig_output_process(&self->dsp);
}

static int MMLDurStream_traverse(MMLDurStream *self, visitproc visit, void *arg)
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

static int MMLDurStream_clear(MMLDurStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void MMLDurStream_dealloc(MMLDurStream *self)
{
    pyo_GC_UNTRACK(self);
    MMLDurStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MMLDurStream_getServer(MMLDurStream *self)
{
    GET_SERVER
}

static PyObject * MMLDurStream_getStream(MMLDurStream *self)
{
    GET_STREAM
}

static PyObject * MMLDurStream_play(MMLDurStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MMLDurStream_out(MMLDurStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MMLDurStream_stop(MMLDurStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MMLDurStream_setMul(MMLDurStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLDurStream_setAdd(MMLDurStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLDurStream_setSub(MMLDurStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLDurStream_setDiv(MMLDurStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLDurStream_multiply(MMLDurStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MMLDurStream_add(MMLDurStream *self, PyObject *arg)
{
    ADD
}

static PyObject * MMLDurStream_sub(MMLDurStream *self, PyObject *arg)
{
    SUB
}

static PyObject * MMLDurStream_div(MMLDurStream *self, PyObject *arg)
{
    DIV
}

static PyObject * MMLDurStream_inplace_multiply(MMLDurStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MMLDurStream_inplace_add(MMLDurStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MMLDurStream_inplace_sub(MMLDurStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MMLDurStream_inplace_div(MMLDurStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MMLDurStream_get_mul(MMLDurStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MMLDurStream_set_mul(MMLDurStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLDurStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLDurStream_get_add(MMLDurStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MMLDurStream_set_add(MMLDurStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLDurStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLDurStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing component constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MMLMAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized MMLMain producer.");
        return NULL;
    }

    MMLMain *source = (MMLMain *)producer;
    if (channel < 0 || channel >= source->poly)
    {
        PyErr_SetString(PyExc_ValueError, "Interpreter component channel is out of range.");
        return NULL;
    }

    const asig_stream *raw = asig_multi_output_get_output(&source->dsp, (size_t)channel + (size_t)3 * source->poly);
    MMLDurStream *self = (MMLDurStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (host_error(
        asig_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            raw,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MMLDurStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native arithmetic properties. */
static PyGetSetDef MMLDurStream_getset[] =
{
    {"mul", (getter)MMLDurStream_get_mul, (setter)MMLDurStream_set_mul, NULL, NULL},
    {"add", (getter)MMLDurStream_get_add, (setter)MMLDurStream_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MMLDurStream_members. */
static PyMemberDef MMLDurStream_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MMLDurStream, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MMLDurStream, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLDurStream_methods. */
static PyMethodDef MMLDurStream_methods[] =
{
    {"getServer", (PyCFunction)MMLDurStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MMLDurStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MMLDurStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)MMLDurStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)MMLDurStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)MMLDurStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MMLDurStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MMLDurStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MMLDurStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLDurStreamType_slots. */
static PyType_Slot MMLDurStreamType_slots[] = {
    {Py_tp_dealloc, MMLDurStream_dealloc},
    {Py_tp_doc, "MMLDurStream objects. Reads a duration channel from a MMLMain object."},
    {Py_tp_traverse, MMLDurStream_traverse},
    {Py_tp_clear, MMLDurStream_clear},
    {Py_tp_methods, MMLDurStream_methods},
    {Py_tp_members, MMLDurStream_members},
    {Py_tp_getset, MMLDurStream_getset},
    {Py_tp_new, MMLDurStream_new},
    {Py_nb_add, MMLDurStream_add},
    {Py_nb_subtract, MMLDurStream_sub},
    {Py_nb_multiply, MMLDurStream_multiply},
    {Py_nb_true_divide, MMLDurStream_div},
    {Py_nb_inplace_add, MMLDurStream_inplace_add},
    {Py_nb_inplace_subtract, MMLDurStream_inplace_sub},
    {Py_nb_inplace_multiply, MMLDurStream_inplace_multiply},
    {Py_nb_inplace_true_divide, MMLDurStream_inplace_div},
    {0, NULL}
};

/* Python type metadata for MMLDurStreamType_spec. */
static PyType_Spec MMLDurStreamType_spec =
{
    "_pyo.MMLDurStream_base",
    sizeof(MMLDurStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MMLDurStreamType_slots
};

PyTypeObject * PyoCreateMMLDurStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MMLDurStreamType_spec, NULL);
}

/* Retained producer plus independently scheduled native component view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} MMLEndStream;

static void MMLEndStream_compute_next_data_frame(MMLEndStream *self)
{
    asig_output_process(&self->dsp);
}

static int MMLEndStream_traverse(MMLEndStream *self, visitproc visit, void *arg)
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

static int MMLEndStream_clear(MMLEndStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void MMLEndStream_dealloc(MMLEndStream *self)
{
    pyo_GC_UNTRACK(self);
    MMLEndStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MMLEndStream_getServer(MMLEndStream *self)
{
    GET_SERVER
}

static PyObject * MMLEndStream_getStream(MMLEndStream *self)
{
    GET_STREAM
}

static PyObject * MMLEndStream_play(MMLEndStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MMLEndStream_out(MMLEndStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MMLEndStream_stop(MMLEndStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MMLEndStream_setMul(MMLEndStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLEndStream_setAdd(MMLEndStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLEndStream_setSub(MMLEndStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLEndStream_setDiv(MMLEndStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLEndStream_multiply(MMLEndStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MMLEndStream_add(MMLEndStream *self, PyObject *arg)
{
    ADD
}

static PyObject * MMLEndStream_sub(MMLEndStream *self, PyObject *arg)
{
    SUB
}

static PyObject * MMLEndStream_div(MMLEndStream *self, PyObject *arg)
{
    DIV
}

static PyObject * MMLEndStream_inplace_multiply(MMLEndStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MMLEndStream_inplace_add(MMLEndStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MMLEndStream_inplace_sub(MMLEndStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MMLEndStream_inplace_div(MMLEndStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MMLEndStream_get_mul(MMLEndStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MMLEndStream_set_mul(MMLEndStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLEndStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLEndStream_get_add(MMLEndStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MMLEndStream_set_add(MMLEndStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLEndStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLEndStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing component constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MMLMAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized MMLMain producer.");
        return NULL;
    }

    MMLMain *source = (MMLMain *)producer;
    if (channel < 0 || channel >= source->poly)
    {
        PyErr_SetString(PyExc_ValueError, "Interpreter component channel is out of range.");
        return NULL;
    }

    const asig_stream *raw = asig_multi_output_get_output(&source->dsp, (size_t)channel + (size_t)4 * source->poly);
    MMLEndStream *self = (MMLEndStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (host_error(
        asig_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            raw,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MMLEndStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native arithmetic properties. */
static PyGetSetDef MMLEndStream_getset[] =
{
    {"mul", (getter)MMLEndStream_get_mul, (setter)MMLEndStream_set_mul, NULL, NULL},
    {"add", (getter)MMLEndStream_get_add, (setter)MMLEndStream_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MMLEndStream_members. */
static PyMemberDef MMLEndStream_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MMLEndStream, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MMLEndStream, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLEndStream_methods. */
static PyMethodDef MMLEndStream_methods[] =
{
    {"getServer", (PyCFunction)MMLEndStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MMLEndStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MMLEndStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)MMLEndStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)MMLEndStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)MMLEndStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MMLEndStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MMLEndStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MMLEndStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLEndStreamType_slots. */
static PyType_Slot MMLEndStreamType_slots[] = {
    {Py_tp_dealloc, MMLEndStream_dealloc},
    {Py_tp_doc, "MMLEndStream objects. Reads a duration channel from a MMLMain object."},
    {Py_tp_traverse, MMLEndStream_traverse},
    {Py_tp_clear, MMLEndStream_clear},
    {Py_tp_methods, MMLEndStream_methods},
    {Py_tp_members, MMLEndStream_members},
    {Py_tp_getset, MMLEndStream_getset},
    {Py_tp_new, MMLEndStream_new},
    {Py_nb_add, MMLEndStream_add},
    {Py_nb_subtract, MMLEndStream_sub},
    {Py_nb_multiply, MMLEndStream_multiply},
    {Py_nb_true_divide, MMLEndStream_div},
    {Py_nb_inplace_add, MMLEndStream_inplace_add},
    {Py_nb_inplace_subtract, MMLEndStream_inplace_sub},
    {Py_nb_inplace_multiply, MMLEndStream_inplace_multiply},
    {Py_nb_inplace_true_divide, MMLEndStream_inplace_div},
    {0, NULL}
};

/* Python type metadata for MMLEndStreamType_spec. */
static PyType_Spec MMLEndStreamType_spec =
{
    "_pyo.MMLEndStream_base",
    sizeof(MMLEndStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MMLEndStreamType_slots
};

PyTypeObject * PyoCreateMMLEndStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MMLEndStreamType_spec, NULL);
}

/* Retained producer plus independently scheduled native component view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} MMLXStream;

static void MMLXStream_compute_next_data_frame(MMLXStream *self)
{
    asig_output_process(&self->dsp);
}

static int MMLXStream_traverse(MMLXStream *self, visitproc visit, void *arg)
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

static int MMLXStream_clear(MMLXStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void MMLXStream_dealloc(MMLXStream *self)
{
    pyo_GC_UNTRACK(self);
    MMLXStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MMLXStream_getServer(MMLXStream *self)
{
    GET_SERVER
}

static PyObject * MMLXStream_getStream(MMLXStream *self)
{
    GET_STREAM
}

static PyObject * MMLXStream_play(MMLXStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MMLXStream_out(MMLXStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MMLXStream_stop(MMLXStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MMLXStream_setMul(MMLXStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLXStream_setAdd(MMLXStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLXStream_setSub(MMLXStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLXStream_setDiv(MMLXStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLXStream_multiply(MMLXStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MMLXStream_add(MMLXStream *self, PyObject *arg)
{
    ADD
}

static PyObject * MMLXStream_sub(MMLXStream *self, PyObject *arg)
{
    SUB
}

static PyObject * MMLXStream_div(MMLXStream *self, PyObject *arg)
{
    DIV
}

static PyObject * MMLXStream_inplace_multiply(MMLXStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MMLXStream_inplace_add(MMLXStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MMLXStream_inplace_sub(MMLXStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MMLXStream_inplace_div(MMLXStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MMLXStream_get_mul(MMLXStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MMLXStream_set_mul(MMLXStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLXStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLXStream_get_add(MMLXStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MMLXStream_set_add(MMLXStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLXStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLXStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing component constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MMLMAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized MMLMain producer.");
        return NULL;
    }

    MMLMain *source = (MMLMain *)producer;
    if (channel < 0 || channel >= source->poly)
    {
        PyErr_SetString(PyExc_ValueError, "Interpreter component channel is out of range.");
        return NULL;
    }

    const asig_stream *raw = asig_multi_output_get_output(&source->dsp, (size_t)channel + (size_t)5 * source->poly);
    MMLXStream *self = (MMLXStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (host_error(
        asig_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            raw,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MMLXStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native arithmetic properties. */
static PyGetSetDef MMLXStream_getset[] =
{
    {"mul", (getter)MMLXStream_get_mul, (setter)MMLXStream_set_mul, NULL, NULL},
    {"add", (getter)MMLXStream_get_add, (setter)MMLXStream_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MMLXStream_members. */
static PyMemberDef MMLXStream_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MMLXStream, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MMLXStream, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLXStream_methods. */
static PyMethodDef MMLXStream_methods[] =
{
    {"getServer", (PyCFunction)MMLXStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MMLXStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MMLXStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)MMLXStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)MMLXStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)MMLXStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MMLXStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MMLXStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MMLXStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLXStreamType_slots. */
static PyType_Slot MMLXStreamType_slots[] = {
    {Py_tp_dealloc, MMLXStream_dealloc},
    {Py_tp_doc, "MMLXStream objects. Reads a Xation channel from a MMLMain object."},
    {Py_tp_traverse, MMLXStream_traverse},
    {Py_tp_clear, MMLXStream_clear},
    {Py_tp_methods, MMLXStream_methods},
    {Py_tp_members, MMLXStream_members},
    {Py_tp_getset, MMLXStream_getset},
    {Py_tp_new, MMLXStream_new},
    {Py_nb_add, MMLXStream_add},
    {Py_nb_subtract, MMLXStream_sub},
    {Py_nb_multiply, MMLXStream_multiply},
    {Py_nb_true_divide, MMLXStream_div},
    {Py_nb_inplace_add, MMLXStream_inplace_add},
    {Py_nb_inplace_subtract, MMLXStream_inplace_sub},
    {Py_nb_inplace_multiply, MMLXStream_inplace_multiply},
    {Py_nb_inplace_true_divide, MMLXStream_inplace_div},
    {0, NULL}
};

/* Python type metadata for MMLXStreamType_spec. */
static PyType_Spec MMLXStreamType_spec =
{
    "_pyo.MMLXStream_base",
    sizeof(MMLXStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MMLXStreamType_slots
};

PyTypeObject * PyoCreateMMLXStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MMLXStreamType_spec, NULL);
}

/* Retained producer plus independently scheduled native component view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} MMLYStream;

static void MMLYStream_compute_next_data_frame(MMLYStream *self)
{
    asig_output_process(&self->dsp);
}

static int MMLYStream_traverse(MMLYStream *self, visitproc visit, void *arg)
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

static int MMLYStream_clear(MMLYStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void MMLYStream_dealloc(MMLYStream *self)
{
    pyo_GC_UNTRACK(self);
    MMLYStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MMLYStream_getServer(MMLYStream *self)
{
    GET_SERVER
}

static PyObject * MMLYStream_getStream(MMLYStream *self)
{
    GET_STREAM
}

static PyObject * MMLYStream_play(MMLYStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MMLYStream_out(MMLYStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MMLYStream_stop(MMLYStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MMLYStream_setMul(MMLYStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLYStream_setAdd(MMLYStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLYStream_setSub(MMLYStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLYStream_setDiv(MMLYStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLYStream_multiply(MMLYStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MMLYStream_add(MMLYStream *self, PyObject *arg)
{
    ADD
}

static PyObject * MMLYStream_sub(MMLYStream *self, PyObject *arg)
{
    SUB
}

static PyObject * MMLYStream_div(MMLYStream *self, PyObject *arg)
{
    DIV
}

static PyObject * MMLYStream_inplace_multiply(MMLYStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MMLYStream_inplace_add(MMLYStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MMLYStream_inplace_sub(MMLYStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MMLYStream_inplace_div(MMLYStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MMLYStream_get_mul(MMLYStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MMLYStream_set_mul(MMLYStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLYStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLYStream_get_add(MMLYStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MMLYStream_set_add(MMLYStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLYStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLYStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing component constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MMLMAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized MMLMain producer.");
        return NULL;
    }

    MMLMain *source = (MMLMain *)producer;
    if (channel < 0 || channel >= source->poly)
    {
        PyErr_SetString(PyExc_ValueError, "Interpreter component channel is out of range.");
        return NULL;
    }

    const asig_stream *raw = asig_multi_output_get_output(&source->dsp, (size_t)channel + (size_t)6 * source->poly);
    MMLYStream *self = (MMLYStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (host_error(
        asig_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            raw,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MMLYStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native arithmetic properties. */
static PyGetSetDef MMLYStream_getset[] =
{
    {"mul", (getter)MMLYStream_get_mul, (setter)MMLYStream_set_mul, NULL, NULL},
    {"add", (getter)MMLYStream_get_add, (setter)MMLYStream_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MMLYStream_members. */
static PyMemberDef MMLYStream_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MMLYStream, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MMLYStream, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLYStream_methods. */
static PyMethodDef MMLYStream_methods[] =
{
    {"getServer", (PyCFunction)MMLYStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MMLYStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MMLYStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)MMLYStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)MMLYStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)MMLYStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MMLYStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MMLYStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MMLYStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLYStreamType_slots. */
static PyType_Slot MMLYStreamType_slots[] = {
    {Py_tp_dealloc, MMLYStream_dealloc},
    {Py_tp_doc, "MMLYStream objects. Reads a Yation channel from a MMLMain object."},
    {Py_tp_traverse, MMLYStream_traverse},
    {Py_tp_clear, MMLYStream_clear},
    {Py_tp_methods, MMLYStream_methods},
    {Py_tp_members, MMLYStream_members},
    {Py_tp_getset, MMLYStream_getset},
    {Py_tp_new, MMLYStream_new},
    {Py_nb_add, MMLYStream_add},
    {Py_nb_subtract, MMLYStream_sub},
    {Py_nb_multiply, MMLYStream_multiply},
    {Py_nb_true_divide, MMLYStream_div},
    {Py_nb_inplace_add, MMLYStream_inplace_add},
    {Py_nb_inplace_subtract, MMLYStream_inplace_sub},
    {Py_nb_inplace_multiply, MMLYStream_inplace_multiply},
    {Py_nb_inplace_true_divide, MMLYStream_inplace_div},
    {0, NULL}
};

/* Python type metadata for MMLYStreamType_spec. */
static PyType_Spec MMLYStreamType_spec =
{
    "_pyo.MMLYStream_base",
    sizeof(MMLYStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MMLYStreamType_slots
};

PyTypeObject * PyoCreateMMLYStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MMLYStreamType_spec, NULL);
}

/* Retained producer plus independently scheduled native component view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} MMLZStream;

static void MMLZStream_compute_next_data_frame(MMLZStream *self)
{
    asig_output_process(&self->dsp);
}

static int MMLZStream_traverse(MMLZStream *self, visitproc visit, void *arg)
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

static int MMLZStream_clear(MMLZStream *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void MMLZStream_dealloc(MMLZStream *self)
{
    pyo_GC_UNTRACK(self);
    MMLZStream_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * MMLZStream_getServer(MMLZStream *self)
{
    GET_SERVER
}

static PyObject * MMLZStream_getStream(MMLZStream *self)
{
    GET_STREAM
}

static PyObject * MMLZStream_play(MMLZStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * MMLZStream_out(MMLZStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * MMLZStream_stop(MMLZStream *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * MMLZStream_setMul(MMLZStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLZStream_setAdd(MMLZStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLZStream_setSub(MMLZStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * MMLZStream_setDiv(MMLZStream *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * MMLZStream_multiply(MMLZStream *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * MMLZStream_add(MMLZStream *self, PyObject *arg)
{
    ADD
}

static PyObject * MMLZStream_sub(MMLZStream *self, PyObject *arg)
{
    SUB
}

static PyObject * MMLZStream_div(MMLZStream *self, PyObject *arg)
{
    DIV
}

static PyObject * MMLZStream_inplace_multiply(MMLZStream *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * MMLZStream_inplace_add(MMLZStream *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * MMLZStream_inplace_sub(MMLZStream *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * MMLZStream_inplace_div(MMLZStream *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * MMLZStream_get_mul(MMLZStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int MMLZStream_set_mul(MMLZStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLZStream_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLZStream_get_add(MMLZStream *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int MMLZStream_set_add(MMLZStream *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = MMLZStream_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * MMLZStream_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    /* Existing component constructor keyword order. */
    static char *keywords[] = {"mainPlayer", "chnl", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|i", keywords, &producer, &channel))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_MMLMAIN)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized MMLMain producer.");
        return NULL;
    }

    MMLMain *source = (MMLMain *)producer;
    if (channel < 0 || channel >= source->poly)
    {
        PyErr_SetString(PyExc_ValueError, "Interpreter component channel is out of range.");
        return NULL;
    }

    const asig_stream *raw = asig_multi_output_get_output(&source->dsp, (size_t)channel + (size_t)7 * source->poly);
    MMLZStream *self = (MMLZStream *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (host_error(
        asig_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            raw,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(MMLZStream_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native arithmetic properties. */
static PyGetSetDef MMLZStream_getset[] =
{
    {"mul", (getter)MMLZStream_get_mul, (setter)MMLZStream_set_mul, NULL, NULL},
    {"add", (getter)MMLZStream_get_add, (setter)MMLZStream_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for MMLZStream_members. */
static PyMemberDef MMLZStream_members[] =
{
    {"server", T_OBJECT_EX, offsetof(MMLZStream, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(MMLZStream, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLZStream_methods. */
static PyMethodDef MMLZStream_methods[] =
{
    {"getServer", (PyCFunction)MMLZStream_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)MMLZStream_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)MMLZStream_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)MMLZStream_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)MMLZStream_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)MMLZStream_setMul, METH_O, "Sets oscillator mul factor."},
    {"setAdd", (PyCFunction)MMLZStream_setAdd, METH_O, "Sets oscillator add factor."},
    {"setSub", (PyCFunction)MMLZStream_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)MMLZStream_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for MMLZStreamType_slots. */
static PyType_Slot MMLZStreamType_slots[] = {
    {Py_tp_dealloc, MMLZStream_dealloc},
    {Py_tp_doc, "MMLZStream objects. Reads a Zation channel from a MMLMain object."},
    {Py_tp_traverse, MMLZStream_traverse},
    {Py_tp_clear, MMLZStream_clear},
    {Py_tp_methods, MMLZStream_methods},
    {Py_tp_members, MMLZStream_members},
    {Py_tp_getset, MMLZStream_getset},
    {Py_tp_new, MMLZStream_new},
    {Py_nb_add, MMLZStream_add},
    {Py_nb_subtract, MMLZStream_sub},
    {Py_nb_multiply, MMLZStream_multiply},
    {Py_nb_true_divide, MMLZStream_div},
    {Py_nb_inplace_add, MMLZStream_inplace_add},
    {Py_nb_inplace_subtract, MMLZStream_inplace_sub},
    {Py_nb_inplace_multiply, MMLZStream_inplace_multiply},
    {Py_nb_inplace_true_divide, MMLZStream_inplace_div},
    {0, NULL}
};

/* Python type metadata for MMLZStreamType_spec. */
static PyType_Spec MMLZStreamType_spec =
{
    "_pyo.MMLZStream_base",
    sizeof(MMLZStream),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    MMLZStreamType_slots
};

PyTypeObject * PyoCreateMMLZStreamType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &MMLZStreamType_spec, NULL);
}