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

#define PY_SSIZE_T_CLEAN

#include <Python.h>
#include <limits.h>
#include <math.h>
#include <assert.h>
#include <stdarg.h>
#include <time.h>
#include <stdlib.h>
#include <pthread.h>

#include "structmember.h"
#include "soundfile.h"
#include "streammodule.h"
#include "pyomodule.h"
#include "servermodule.h"
#include "random.h"

#ifdef USE_PORTAUDIO
#include "ad_portaudio.h"
#else
int Server_pa_init(Server *self) { return -10; };
int Server_pa_deinit(Server *self) { return 0; };
int Server_pa_start(Server *self) { return 0; };
int Server_pa_stop(Server *self) { return 0; };
int Server_pa_in_callback(Server *self)
{
    (void)self;

    return 0;
}
#endif

#ifdef USE_PULSEAUDIO

#include "ad_pulse.h"

#else
/* Report unavailable PulseAudio support through the normal backend boot path. */
int Server_pulse_init(Server *self)
{
    (void)self;

    return -10;
}

int Server_pulse_deinit(Server *self)
{
    (void)self;

    return 0;
}

int Server_pulse_start(Server *self)
{
    (void)self;

    return -10;
}

int Server_pulse_stop(Server *self)
{
    (void)self;

    return 0;
}

#endif // USE_PULSEAUDIO

#ifdef USE_WASAPI

#include "ad_wasapi.h"

#else
/* Keep unavailable native Windows audio explicit on non-Windows or disabled builds. */
int Server_wasapi_init(Server *self)
{
    (void)self;

    return -10;
}

int Server_wasapi_deinit(Server *self)
{
    (void)self;

    return 0;
}

int Server_wasapi_start(Server *self)
{
    (void)self;

    return -10;
}

int Server_wasapi_stop(Server *self)
{
    (void)self;

    return 0;
}

int Server_wasapi_in_callback(Server *self)
{
    (void)self;

    return 0;
}

PyObject *Server_getWasapiInfo(Server *self, PyObject *unused)
{
    (void)self;
    (void)unused;
    PyErr_SetString(PyExc_RuntimeError, "Pyo was built without native WASAPI support.");

    return NULL;
}
#endif // USE_WASAPI

#ifdef USE_ASIO

#include "ad_asio.h"

#else
/* Keep unavailable native Windows audio explicit on non-Windows or disabled builds. */
int Server_asio_init(Server *self)
{
    (void)self;

    return -10;
}

int Server_asio_deinit(Server *self)
{
    (void)self;

    return 0;
}

int Server_asio_start(Server *self)
{
    (void)self;

    return -10;
}

int Server_asio_stop(Server *self)
{
    (void)self;

    return 0;
}

int Server_asio_in_callback(Server *self)
{
    (void)self;

    return 0;
}

PyObject *Server_getAsioInfo(Server *self, PyObject *unused)
{
    (void)self;
    (void)unused;
    PyErr_SetString(PyExc_RuntimeError, "Pyo was built without native ASIO support.");

    return NULL;
}
PyObject *Server_asioControlPanel(Server *self, PyObject *unused)
{
    return Server_getAsioInfo(self, unused);
}

#endif // USE_ASIO

#ifdef USE_JACK
#include "ad_jack.h"
#else
int Server_jack_init(Server *self) { return -10; };
int Server_jack_deinit(Server *self) { return 0; };
int Server_jack_start(Server *self) { return 0; };
int Server_jack_stop(Server *self) { return 0; };
int jack_input_port_set_names(Server *self) { return 0; };
int jack_output_port_set_names(Server *self) { return 0; };
int jack_midi_input_port_set_name(Server *self) { return 0; };
int jack_midi_output_port_set_name(Server *self) { return 0; };
void jack_noteout(Server *self, int pit, int vel, int chan, long timestamp) {};
void jack_afterout(Server *self, int pit, int vel, int chan, long timestamp) {};
void jack_ctlout(Server *self, int ctlnum, int value, int chan, long timestamp) {};
void jack_programout(Server *self, int value, int chan, long timestamp) {};
void jack_pressout(Server *self, int value, int chan, long timestamp) {};
void jack_bendout(Server *self, int value, int chan, long timestamp) {};
void jack_makenote(Server *self, int pit, int vel, int dur, int chan) {};

#endif

#ifdef USE_COREAUDIO
#include "ad_coreaudio.h"
#else
int Server_coreaudio_init(Server *self) { return -10; };
int Server_coreaudio_deinit(Server *self) { return 0; };
int Server_coreaudio_start(Server *self) { return 0; };
int Server_coreaudio_stop(Server *self) { return 0; };
#endif

#ifdef USE_PORTMIDI
#include "md_portmidi.h"
#else
void portmidiGetEvents(Server *self) {};
int Server_pm_init(Server *self) { return -10; };
int Server_pm_deinit(Server *self) { return 0; };
void pm_noteout(Server *self, int pit, int vel, int chan, long timestamp) {};
void pm_afterout(Server *self, int pit, int vel, int chan, long timestamp) {};
void pm_ctlout(Server *self, int ctlnum, int value, int chan, long timestamp) {};
void pm_programout(Server *self, int value, int chan, long timestamp) {};
void pm_pressout(Server *self, int value, int chan, long timestamp) {};
void pm_bendout(Server *self, int value, int chan, long timestamp) {};
void pm_sysexout(Server *self, const unsigned char *msg, size_t size, long timestamp)
{
    (void)self;
    (void)msg;
    (void)size;
    (void)timestamp;
}

void pm_makenote(Server *self, int pit, int vel, int dur, int chan) {};
long pm_get_current_time() { return 0; };
#endif

/* Function called by any new pyo object to get a pointer to the current server. */
PyObject *
PyServer_get_server()
{
    PyoModuleState *state = PyoState_Get();

    if (state == NULL)
        return NULL;

    if (state->current_server_id < 0 || state->current_server_id >= MAX_NBR_SERVER)
        return NULL;

    // Returns a borrowed reference
    return (PyObject *)state->servers[state->current_server_id];
}

/** Random generator and object seeds. **/
/****************************************/

static const int rnd_objs_mult[PYO_NUM_RND_OBJS] = {1993, 1997, 1999, 2003, 2011, 2017, 2027, 2029, 2039, 2053, 2063, 2069,
                                                    2081, 2083, 2087, 2089, 2099, 2111, 2113, 2129, 2131, 2137, 2141, 2143,
                                                    2153, 2161, 2179, 2203, 2207
                                                   };

/* Linear congruential pseudo-random generator. */
unsigned int pyorand()
{
    PyoModuleState *state = PyoState_Get();

    if (state == NULL)
        return 1u;

    return asig_random_next(&state->rand_seed);
}

/** Stream IDs **/
/****************/
int
Server_getNewStreamId(Server *self)
{
    return asig_server_new_stream_id(&self->dsp);
}

/** Logging levels. **/
/*********************/

/* Errors should indicate failure to execute a request. */
void
Server_error(Server *self, char * format, ...)
{
    if (self->verbosity & 1)
    {
        char buffer[256];
        va_list args;
        va_start (args, format);
        if (vsnprintf(buffer, 255, format, args) >= 255)
            buffer[255] = '\0';
        va_end (args);

        PySys_WriteStdout("Pyo error: %s", buffer);
    }
}

/* Messages should print useful or relevant information, or
   information requested by the user. */
void
Server_message(Server *self, char * format, ...)
{
    if (self->verbosity & 2)
    {
        char buffer[256];
        va_list args;
        va_start (args, format);
        if (vsnprintf(buffer, 255, format, args) >= 255)
            buffer[255] = '\0';
        va_end (args);

        PySys_WriteStdout("Pyo message: %s", buffer);
    }
}

/* Warnings should be used when an unexpected or unusual
   choice was made by pyo. */
void
Server_warning(Server *self, char * format, ...)
{
#ifndef NO_MESSAGES

    if (self->verbosity & 4)
    {
        char buffer[256];
        va_list args;
        va_start (args, format);
        if (vsnprintf(buffer, 255, format, args) >= 255)
            buffer[255] = '\0';
        va_end (args);

        PySys_WriteStdout("Pyo warning: %s", buffer);
    }

#endif
}

/* Debug messages should print internal information which
   might be necessary for debugging internal conditions. */
void
Server_debug(Server *self, char * format, ...)
{
    if (self->verbosity & 8)
    {
        char buffer[256];
        va_list args;
        va_start (args, format);
        if (vsnprintf(buffer, 255, format, args) >= 255)
            buffer[255] = '\0';
        va_end (args);

        PySys_WriteStdout("Pyo debug: %s", buffer);
    }
}

/** Manual server. **/
/*********************/
int Server_manual_init(Server *self) { return 0; };
int Server_manual_deinit(Server *self) { return 0; };
int Server_manual_start(Server *self) { return 0; }
int Server_manual_stop(Server *self) { return 0; }

void
Server_manual_process(Server *self)
{
    if (self->audio_be_type == PyoManual && self->server_started == 1)
        Server_process_buffers(self);
}

/* Finalize the server-owned native file while preserving an earlier write failure. */
static asig_status Server_close_recording(Server *self)
{
    asig_status status = asig_soundfile_close(self->recfile);
    PyMem_RawFree(self->recfile);
    self->recfile = NULL;
    if (self->rec_status == ASIG_OK)
    {
        self->rec_status = status;
    }

    return self->rec_status;
}

/** Offline server. **/
/*********************/

static int
offline_process_block(Server *arg)
{
    Server *server = (Server *) arg;
    Server_process_buffers(server);
    return 0;
}

int Server_offline_init(Server *self) { return 0; };
int Server_offline_deinit(Server *self) { return 0; };

void
*Server_offline_thread(void *arg)
{
    int numBlocks;
    Server *self;
    self = (Server *)arg;

    PyGILState_STATE s = PyGILState_Ensure();

    if (self->recdur < 0)
    {
        Server_error(self, "Duration must be specified for Offline Server (see Server.recordOptions).");
    }
    else
    {
        Server_message(self, "Offline Server rendering file %s dur=%f\n", self->recpath, self->recdur);
        numBlocks = ceil(self->recdur * self->dsp.sampling_rate / self->dsp.buffer_size);
        Server_debug(self, "Offline Server rendering, number of blocks = %i\n", numBlocks);
        int opened = Server_start_rec_internal(self, self->recpath) == 0;

        while (opened && numBlocks-- > 0 && self->server_stopped == 0 && self->rec_status == ASIG_OK)
        {
            offline_process_block((Server *) self);
        }

        self->server_started = 0;
        self->record = 0;
        asig_status close_status = Server_close_recording(self);
        if (!opened || close_status != ASIG_OK)
        {
            Server_error(self, "Offline recording failed.\n");
        }

        Server_message(self, "Offline Server rendering finished.\n");
    }

    PyGILState_Release(s);

    return NULL;
}

int
Server_offline_nb_start(Server *self)
{
    pthread_t offthread;
    pthread_create(&offthread, NULL, Server_offline_thread, self);
    return 0;
}

int
Server_offline_start(Server *self)
{
    int numBlocks;

    if (self->recdur < 0)
    {
        self->rec_start_status = ASIG_INVALID_ARGUMENT;
        self->server_started = 0;
        self->server_stopped = 1;
        Server_error(self, "Duration must be specified for Offline Server (see Server.recordOptions).");
        return -1;
    }

    Server_message(self, "Offline Server rendering file %s dur=%f\n", self->recpath, self->recdur);
    numBlocks = ceil(self->recdur * self->dsp.sampling_rate / self->dsp.buffer_size);
    Server_debug(self, "Offline Server rendering, number of blocks = %i\n", numBlocks);
    if (Server_start_rec_internal(self, self->recpath) < 0)
    {
        self->server_started = 0;
        self->server_stopped = 1;
        return -1;
    }

    while (numBlocks-- > 0 && self->server_stopped == 0 && self->rec_status == ASIG_OK)
    {
        offline_process_block((Server *) self);
    }

    self->server_started = 0;
    self->server_stopped = 1;
    self->record = 0;
    asig_status close_status = Server_close_recording(self);
    Server_message(self, "Offline Server rendering finished.\n");

    return close_status == ASIG_OK ? 0 : -1;
}

int
Server_offline_stop(Server *self)
{
    self->server_stopped = 1;
    return 0;
}

/** Embedded server. **/
/**********************/

int Server_embedded_init(Server *self) { return 0; };
int Server_embedded_deinit(Server *self) { return 0; };

/* interleaved embedded callback */
int
Server_embedded_i_start(Server *self)
{
    Server_process_buffers(self);
    self->midi_count = 0;
    return 0;
}

int
Server_embedded_i_startIdx(int idx)
{
    PyoModuleState *state = PyoState_Get();

    if (state != NULL && idx >= 0 && idx < MAX_NBR_SERVER && state->servers[idx] != NULL)
        Server_embedded_i_start(state->servers[idx]);

    return 0;
}

/* non-interleaved embedded callback */
int
Server_embedded_ni_start(Server *self)
{
    int i, j;
    float out[self->dsp.buffer_size * self->nchnls];

    Server_process_buffers(self);

    for (i = 0; i < (self->dsp.buffer_size * self->nchnls); i++)
    {
        out[i] = self->output_buffer[i];
    }

    for (i = 0; i < self->dsp.buffer_size; i++)
    {
        for (j = 0; j < self->nchnls; j++)
        {
            self->output_buffer[(j * self->dsp.buffer_size) + i] = out[(i * self->nchnls) + j];
        }
    }

    self->midi_count = 0;
    return 0;
}

int
Server_embedded_ni_startIdx(int idx)
{
    PyoModuleState *state = PyoState_Get();

    if (state != NULL && idx >= 0 && idx < MAX_NBR_SERVER && state->servers[idx] != NULL)
        Server_embedded_ni_start(state->servers[idx]);

    return 0;
}

int
Server_embedded_start(Server *self)
{
    return 0;
}

int
Server_embedded_stop(Server *self)
{
    return 0;
}

/** Main Processing functions. **/
/********************************/

/* Per-call hook context preserves the existing GIL boundaries. */
typedef struct {
    Server *server;
    PyGILState_STATE gil;
} ServerRenderContext;

static void Server_before_block(void *context)
{
    ServerRenderContext *render = context;
    Server *server = render->server;
    render->gil = PyGILState_Ensure();
    if (server->dsp.elapsed_samples == 0)
        server->midi_time_offset = pm_get_current_time();
    if (server->CALLBACK != NULL) {
        PyObject *tuple = PyTuple_New(0);
        if (tuple == NULL) {
            PyErr_Print();
            return;
        }
        PyObject *result = PyObject_Call(server->CALLBACK, tuple, NULL);
        Py_DECREF(tuple);
        if (result == NULL)
            PyErr_Print();
        else
            Py_DECREF(result);
    }
}

static void Server_after_streams(void *context)
{
    Server *server = ((ServerRenderContext *)context)->server;
    if (server->withGUI == 1 && server->nchnls <= 16)
        Server_process_gui(server);
    if (server->withTIME == 1)
        Server_process_time(server);
}

static void Server_before_output(void *context)
{
    PyGILState_Release(((ServerRenderContext *)context)->gil);
}

void
Server_process_buffers(Server *server)
{
    static const asig_server_hooks hooks = {
        Server_before_block, Server_after_streams, Server_before_output
    };
    ServerRenderContext context = {server, 0};
    server->rendering = 1;
    asig_server_process(&server->dsp, server->output_buffer, &hooks, &context);
    server->rendering = 0;
    /* File I/O remains a host adapter operation, outside the GIL as before. */
    if (server->record == 1)
    {
        size_t written = 0;
        asig_status status = asig_soundfile_write_float(
            server->recfile,
            server->output_buffer,
            (size_t)server->dsp.buffer_size,
            &written
        );
        if (status != ASIG_OK || written != (size_t)server->dsp.buffer_size)
        {
            server->rec_status = status == ASIG_OK ? ASIG_IO_ERROR : status;
            server->record = 0;
        }
    }
}

void
Server_process_gui(Server *server)
{
    float rms[server->nchnls];
    asig_server_peak_squared(server->output_buffer, server->dsp.buffer_size, server->nchnls, rms);
    asig_server_smooth_meter(rms, server->lastRms, server->nchnls);

    if (server->gcount <= server->numPass)
    {
        server->gcount++;
    }
    else
    {
        switch (server->nchnls)
        {
            case 1:
                PYO_CALL_METHOD(server->GUI, "setRms", "f", server->lastRms[0]);
                break;

            case 2:
                PYO_CALL_METHOD(server->GUI, "setRms", "ff", server->lastRms[0], server->lastRms[1]);
                break;

            case 3:
                PYO_CALL_METHOD(server->GUI, "setRms", "fff", server->lastRms[0], server->lastRms[1], server->lastRms[2]);
                break;

            case 4:
                PYO_CALL_METHOD(server->GUI, "setRms", "ffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3]);
                break;

            case 5:
                PYO_CALL_METHOD(server->GUI, "setRms", "fffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4]);
                break;

            case 6:
                PYO_CALL_METHOD(server->GUI, "setRms", "ffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5]);
                break;

            case 7:
                PYO_CALL_METHOD(server->GUI, "setRms", "fffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6]);
                break;

            case 8:
                PYO_CALL_METHOD(server->GUI, "setRms", "ffffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6], server->lastRms[7]);
                break;

            case 9:
                PYO_CALL_METHOD(server->GUI, "setRms", "fffffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6], server->lastRms[7], server->lastRms[8]);
                break;

            case 10:
                PYO_CALL_METHOD(server->GUI, "setRms", "ffffffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6], server->lastRms[7], server->lastRms[8], server->lastRms[9]);
                break;

            case 11:
                PYO_CALL_METHOD(server->GUI, "setRms", "fffffffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6], server->lastRms[7], server->lastRms[8], server->lastRms[9], server->lastRms[10]);
                break;

            case 12:
                PYO_CALL_METHOD(server->GUI, "setRms", "ffffffffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6], server->lastRms[7], server->lastRms[8], server->lastRms[9], server->lastRms[10], server->lastRms[11]);
                break;

            case 13:
                PYO_CALL_METHOD(server->GUI, "setRms", "fffffffffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6], server->lastRms[7], server->lastRms[8], server->lastRms[9], server->lastRms[10], server->lastRms[11], server->lastRms[12]);
                break;

            case 14:
                PYO_CALL_METHOD(server->GUI, "setRms", "ffffffffffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6], server->lastRms[7], server->lastRms[8], server->lastRms[9], server->lastRms[10], server->lastRms[11], server->lastRms[12], server->lastRms[13]);
                break;

            case 15:
                PYO_CALL_METHOD(server->GUI, "setRms", "fffffffffffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6], server->lastRms[7], server->lastRms[8], server->lastRms[9], server->lastRms[10], server->lastRms[11], server->lastRms[12], server->lastRms[13], server->lastRms[14]);
                break;

            case 16:
                PYO_CALL_METHOD(server->GUI, "setRms", "ffffffffffffffff", server->lastRms[0], server->lastRms[1], server->lastRms[2], server->lastRms[3], server->lastRms[4], server->lastRms[5], server->lastRms[6], server->lastRms[7], server->lastRms[8], server->lastRms[9], server->lastRms[10], server->lastRms[11], server->lastRms[12], server->lastRms[13], server->lastRms[14], server->lastRms[15]);
                break;
        }

        server->gcount = 0;
    }
}

void
Server_process_time(Server *server)
{
    int hours, minutes, seconds, milliseconds;
    float sr = server->dsp.sampling_rate;
    double sampsToSecs;

    if (server->tcount <= server->timePass)
    {
        server->tcount++;
    }
    else
    {
        sampsToSecs = (double)(server->dsp.elapsed_samples / sr);
        seconds = (int)sampsToSecs;
        milliseconds = (int)((sampsToSecs - seconds) * 1000);
        minutes = seconds / 60;
        hours = minutes / 60;
        minutes = minutes % 60;
        seconds = seconds % 60;
        PYO_CALL_METHOD(server->TIME, "setTime", "iiii", hours, minutes, seconds, milliseconds);
        server->tcount = 0;
    }
}

static int
Server_traverse(Server *self, visitproc visit, void *arg)
{
    Py_VISIT(self->GUI);
    Py_VISIT(self->TIME);

    if (self->CALLBACK != NULL)
        Py_VISIT(self->CALLBACK);

    Py_VISIT(self->streams);
    Py_VISIT(self->asio_driver);
    Py_VISIT(self->asio_input_channels);
    Py_VISIT(self->asio_output_channels);
    Py_VISIT(self->wasapi_input_device);
    Py_VISIT(self->wasapi_output_device);
    Py_VISIT(self->jackInputPortNames);
    Py_VISIT(self->jackOutputPortNames);
    Py_VISIT(self->jackMidiInputPortName);
    Py_VISIT(self->jackMidiOutputPortName);
    Py_VISIT(self->jackAutoConnectInputPorts);
    Py_VISIT(self->jackAutoConnectOutputPorts);
    Py_VISIT(self->jackAutoConnectMidiInputPort);
    Py_VISIT(self->jackAutoConnectMidiOutputPort);
    return 0;
}

static int
Server_clear(Server *self)
{
    Py_CLEAR(self->GUI);
    Py_CLEAR(self->TIME);

    if (self->CALLBACK != NULL)
        Py_CLEAR(self->CALLBACK);

    asig_server_clear(&self->dsp);
    Py_CLEAR(self->streams);
    Py_CLEAR(self->asio_driver);
    Py_CLEAR(self->asio_input_channels);
    Py_CLEAR(self->asio_output_channels);
    Py_CLEAR(self->wasapi_input_device);
    Py_CLEAR(self->wasapi_output_device);
    Py_CLEAR(self->jackInputPortNames);
    Py_CLEAR(self->jackOutputPortNames);
    Py_CLEAR(self->jackMidiInputPortName);
    Py_CLEAR(self->jackMidiOutputPortName);
    Py_CLEAR(self->jackAutoConnectInputPorts);
    Py_CLEAR(self->jackAutoConnectOutputPorts);
    Py_CLEAR(self->jackAutoConnectMidiInputPort);
    Py_CLEAR(self->jackAutoConnectMidiOutputPort);
    return 0;
}

static void
Server_dealloc(Server* self)
{
    if (self->server_booted == 1)
        Server_shutdown(self);

    Server_close_recording(self);
    Server_clear(self);
    asig_server_destroy(&self->dsp);
    asig_input_buffer_clear(&self->capture_input);
    PyMem_RawFree(self->input_buffer);
    PyMem_RawFree(self->output_buffer);
    PyMem_RawFree(self->serverName);

    if (self->withGUI == 1)
        PyMem_RawFree(self->lastRms);

    PyoModuleState *state = PyoState_Get();
    if (state != NULL && self->thisServerID >= 0 && self->thisServerID < MAX_NBR_SERVER)
        state->servers[self->thisServerID] = NULL;
    Py_TYPE(self)->tp_free((PyObject*)self);
}

static PyObject *
Server_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    /* Unused variables to allow the safety check of the embedded audio backend. */
    double samplingRate = 44100.0;
    int  nchnls = 2;
    int  ichnls = 2;
    int  bufferSize = 256;
    int  duplex = 0;
    int  verbosity = 7;
    char *audioType = "portaudio";
    char *midiType = "portmidi";
    char *serverName = "pyo";

    static char *kwlist[] = {"sr", "nchnls", "buffersize", "duplex", "audio", "jackname", "ichnls", "midi", "verbosity", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|diiissisi", kwlist,
                                      &samplingRate, &nchnls, &bufferSize, &duplex, &audioType, &serverName, &ichnls, &midiType, &verbosity))
    {
        return NULL;
    }

    int server_id = 0;
    PyoModuleState *state = PyoState_Get();

    if (state == NULL)
    {
        PyErr_SetString(PyExc_RuntimeError, "pyo module state is unavailable.");
        return NULL;
    }

    /* find the first free serverID */
    for (server_id = 0; server_id < MAX_NBR_SERVER; server_id++)
    {
        if (state->servers[server_id] == NULL)
        {
            break;
        }
    }

    if (server_id == MAX_NBR_SERVER)
    {
        PyErr_SetString(PyExc_RuntimeError, "You are already using the maximum number of server allowed!\n");
        Py_RETURN_NONE;
    }

    Server *self;
    self = (Server *)type->tp_alloc(type, 0);
    if (self == NULL)
        return NULL;
    self->server_booted = 0;
    asig_server_init(&self->dsp, NULL);
    asig_input_buffer_clear(&self->capture_input);
    self->audio_be_data = NULL;
    self->midi_be_data = NULL;
    self->serverName = (char *) PyMem_RawCalloc(32, sizeof(char));
    self->jackautoin = 1;
    self->jackautoout = 1;
    self->streams = PyList_New(0);
    self->jackInputPortNames = PyBytes_FromString("");
    self->jackOutputPortNames = PyBytes_FromString("");
    self->jackMidiInputPortName = PyBytes_FromString("");
    self->jackMidiOutputPortName = PyBytes_FromString("");
    self->jackAutoConnectInputPorts = PyList_New(0);
    self->jackAutoConnectOutputPorts = PyList_New(0);
    self->jackAutoConnectMidiInputPort = PyList_New(0);
    self->jackAutoConnectMidiOutputPort = PyList_New(0);
    self->isJackTransportSlave = 0;
    self->jack_transport_state = 0;
    self->withJackMidi = 0;
    self->dsp.sampling_rate = 44100.0;
    self->nchnls = 2;
    self->ichnls = 2;
    self->record = 0;
    self->dsp.buffer_size = 256;
    self->duplex = 0;
    self->input = -1;
    self->output = -1;
#ifdef __APPLE__
    self->inprocid = NULL;
    self->outprocid = NULL;
#endif
    self->input_offset = 0;
    self->output_offset = 0;
    self->midiin_count = 0;
    self->midiout_count = 0;
    self->midi_input = -1;
    self->midi_output = -1;
    self->midiActive = 1;
    self->allowMMMapper = 0; // Disable Microsoft MIDI Mapper by default.
    self->midi_time_offset = 0;
    self->dsp.amp = self->resetAmp = 1.;
    self->dsp.current_amp = self->dsp.last_amp = 0.; // If set to 0, there is a 5ms fadein at server start.
    self->withGUI = 0;
    self->withTIME = 0;
    self->verbosity = 7;
    self->recdur = -1;
    self->recformat = 0;
    self->rectype = 0;
    self->recquality = 0.4;
    self->globalDur = 0.0;
    self->globalDel = 0.0;
    self->startoffset = 0.0;
    self->globalSeed = 0;
    self->autoStartChildren = 0;
    self->CALLBACK = NULL;
    self->thisServerID = server_id;
    state->current_server_id = server_id;
    Py_XDECREF(state->servers[server_id]);
    state->servers[server_id] = (Server *)self;
    return (PyObject *)self;
}

static int
Server_init(Server *self, PyObject *args, PyObject *kwds)
{
    static char *kwlist[] = {"sr", "nchnls", "buffersize", "duplex", "audio", "jackname", "ichnls", "midi", "verbosity", NULL};

    char *audioType = "portaudio";
    char *midiType = "portmidi";
    char *serverName = "pyo";

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|diiissisi", kwlist,
                                      &self->dsp.sampling_rate, &self->nchnls, &self->dsp.buffer_size, &self->duplex, &audioType, &serverName, &self->ichnls, &midiType, &self->verbosity))
        return -1;

    self->wasapi_exclusive = strcmp(audioType, "wasapi_exclusive") == 0;
    self->wasapi_period = 0;
    self->portaudio_host_type = 0;
    Py_CLEAR(self->asio_driver);
    Py_CLEAR(self->asio_input_channels);
    Py_CLEAR(self->asio_output_channels);
    Py_CLEAR(self->wasapi_input_device);
    Py_CLEAR(self->wasapi_output_device);

    if (strcmp(audioType, "asio") == 0)
    {
        self->audio_be_type = PyoAsio;
    }
    else if (strcmp(audioType, "wasapi") == 0 || self->wasapi_exclusive)
    {
        self->audio_be_type = PyoWasapi;
    }
    else if (strcmp(audioType, "jack") == 0)
    {
        self->audio_be_type = PyoJack;
    }
    else if (strcmp(audioType, "pulseaudio") == 0)
    {
        self->audio_be_type = PyoPulseAudio;
    }
    else if (strcmp(audioType, "portaudio") == 0 || strcmp(audioType, "pa") == 0 )
    {
        self->audio_be_type = PyoPortaudio;
    }
    else if (strcmp(audioType, "coreaudio") == 0)
    {
        self->audio_be_type = PyoCoreaudio;
    }
    else if (strcmp(audioType, "offline") == 0)
    {
        self->audio_be_type = PyoOffline;
    }
    else if (strcmp(audioType, "offline_nb") == 0)
    {
        self->audio_be_type = PyoOfflineNB;
    }
    else if (strcmp(audioType, "embedded") == 0)
    {
        self->audio_be_type = PyoEmbedded;
    }
    else if (strcmp(audioType, "manual") == 0)
    {
        self->audio_be_type = PyoManual;
    }
    else
    {
        Server_warning(self, "Unknown audio type. Using Portaudio\n");
        self->audio_be_type = PyoPortaudio;
    }

    self->withJackMidi = 0;

    if (strcmp(midiType, "portmidi") == 0 || strcmp(midiType, "pm") == 0 )
    {
        self->midi_be_type = PyoPortmidi;
    }
    else if (strcmp(midiType, "jack") == 0)
    {
        self->midi_be_type = PyoJackMidi;
        self->withJackMidi = 1;
    }
    else
    {
        Server_warning(self, "Unknown midi type. Using Portmidi\n");
        self->midi_be_type = PyoPortmidi;
    }

    strncpy(self->serverName, serverName, 32);

    if (strlen(serverName) > 31)
    {
        self->serverName[31] = '\0';
    }

    return 0;
}

/** Server's setters. **/
/***********************/

static PyObject *
Server_setDefaultRecPath(Server *self, PyObject *args, PyObject *kwds)
{
    static char *kwlist[] = {"path", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "s", kwlist, &self->recpath))
        return NULL;

    Py_RETURN_NONE;
}

static PyObject *
Server_setInputOffset(Server *self, PyObject *arg)
{
    if (self->server_booted)
    {
        Server_warning(self, "Can't change input offset when the Server is already booted.\n");
        Py_RETURN_NONE;
    }

    if (arg != NULL)
    {
        if (PyLong_Check(arg))
            self->input_offset = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setOutputOffset(Server *self, PyObject *arg)
{
    if (self->server_booted)
    {
        Server_warning(self, "Can't change output offset when the Server is already booted.\n");
        Py_RETURN_NONE;
    }

    if (arg != NULL)
    {
        if (PyLong_Check(arg))
            self->output_offset = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setInputDevice(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyLong_Check(arg))
            self->input = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setInOutDevice(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyLong_Check(arg))
        {
            self->input = PyLong_AsLong(arg);
            self->output = PyLong_AsLong(arg);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setOutputDevice(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyLong_Check(arg))
            self->output = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}


/* Copy validated routing selectors for an adapter; the adapter frees them with PyMem_RawFree. */
int *Server_asio_selectors(PyObject *channels, int count)
{
    if (!channels)
    {
        return NULL;
    }

    if (PyTuple_GET_SIZE(channels) != count)
    {
        PyErr_SetString(PyExc_ValueError, "ASIO selector count must match the server channel count.");

        return NULL;
    }

    int *selectors = PyMem_RawCalloc((size_t)count, sizeof(int));
    if (!selectors)
    {
        PyErr_NoMemory();

        return NULL;
    }

    for (int index = 0; index < count; index++)
    {
        selectors[index] = (int)PyLong_AsLong(PyTuple_GET_ITEM(channels, index));
    }

    return selectors;
}

static PyObject *Server_setPortaudioHost(Server *self, PyObject *arg)
{
    long host = PyLong_AsLong(arg);
    if (PyErr_Occurred())
    {
        return NULL;
    }

    if (self->server_booted || host < 0 || host > INT_MAX)
    {
        PyErr_SetString(PyExc_ValueError, "Set a valid PortAudio host type before booting.");

        return NULL;
    }

    self->portaudio_host_type = (int)host;
    Py_RETURN_NONE;
}

static PyObject *Server_setAsioOptions(Server *self, PyObject *args, PyObject *keywords)
{
    static char *names[] = {"driver", "input_channels", "output_channels", NULL};
    PyObject *driver = Py_None;
    PyObject *input = Py_None;
    PyObject *output = Py_None;
    if (!PyArg_ParseTupleAndKeywords(args, keywords, "|OOO", names, &driver, &input, &output))
    {
        return NULL;
    }

    if (self->server_booted)
    {
        PyErr_SetString(PyExc_RuntimeError, "Configure ASIO options before booting the server.");

        return NULL;
    }

    if (driver != Py_None)
    {
        Py_ssize_t size;
        const char *text = PyUnicode_Check(driver) ? PyUnicode_AsUTF8AndSize(driver, &size) : NULL;
        if (!text || !size || (Py_ssize_t)strlen(text) != size)
        {
            if (!PyErr_Occurred())
            {
                PyErr_SetString(PyExc_ValueError, "ASIO driver must be a nonempty Unicode CLSID without NUL.");
            }

            return NULL;
        }
    }

    PyObject *routes[2] = {NULL, NULL};
    PyObject *sources[2] = {input, output};
    for (int direction = 0; direction < 2; direction++)
    {
        if (sources[direction] == Py_None)
        {
            continue;
        }

        routes[direction] = PySequence_Tuple(sources[direction]);
        if (!routes[direction])
        {
            goto fail;
        }

        Py_ssize_t count = PyTuple_GET_SIZE(routes[direction]);
        int expected = direction ? self->nchnls : (self->duplex ? self->ichnls : 0);
        if (count != expected)
        {
            PyErr_SetString(PyExc_ValueError, "ASIO selector count must match the server channel count.");
            goto fail;
        }

        for (Py_ssize_t index = 0; index < count; index++)
        {
            long value = PyLong_AsLong(PyTuple_GET_ITEM(routes[direction], index));
            if (PyErr_Occurred())
            {
                goto fail;
            }

            if (value < 0 || value > INT_MAX)
            {
                PyErr_SetString(PyExc_ValueError, "ASIO channel indexes must be nonnegative integers.");
                goto fail;
            }

            for (Py_ssize_t previous = 0; previous < index; previous++)
            {
                if (value == PyLong_AsLong(PyTuple_GET_ITEM(routes[direction], previous)))
                {
                    PyErr_SetString(PyExc_ValueError, "ASIO channel selectors must be distinct.");
                    goto fail;
                }
            }
        }
    }

    Py_XSETREF(self->asio_driver, driver == Py_None ? NULL : Py_NewRef(driver));
    Py_XSETREF(self->asio_input_channels, routes[0]);
    Py_XSETREF(self->asio_output_channels, routes[1]);
    Py_RETURN_NONE;

fail:
    Py_XDECREF(routes[0]);
    Py_XDECREF(routes[1]);

    return NULL;
}

static PyObject *Server_setWasapiOptions(Server *self, PyObject *args, PyObject *keywords)
{
    /* Endpoint IDs are retained as Unicode and converted to UTF-8 only while opening the native driver. */
    static char *names[] = {"exclusive", "period", "input_device", "output_device", NULL};
    int exclusive = self->wasapi_exclusive;
    PyObject *mode = Py_None;
    Py_ssize_t period = 0;
    PyObject *input = Py_None;
    PyObject *output = Py_None;
    if (!PyArg_ParseTupleAndKeywords(args, keywords, "|OnOO", names, &mode, &period, &input, &output))
    {
        return NULL;
    }

    if (mode != Py_None)
    {
        exclusive = PyObject_IsTrue(mode);
        if (exclusive < 0)
        {
            return NULL;
        }
    }

    if (self->server_booted)
    {
        PyErr_SetString(PyExc_RuntimeError, "Configure WASAPI options before booting the server.");

        return NULL;
    }

    if (period < 0 || (uintmax_t)period > UINT_MAX)
    {
        PyErr_SetString(PyExc_ValueError, "WASAPI period must be a nonnegative frame count.");

        return NULL;
    }

    PyObject *devices[] = {input, output};
    for (size_t index = 0; index < 2; index++)
    {
        if (devices[index] != Py_None)
        {
            if (!PyUnicode_Check(devices[index]))
            {
                PyErr_SetString(PyExc_TypeError, "WASAPI devices must be Unicode endpoint IDs or None.");

                return NULL;
            }

            Py_ssize_t length;
            const char *text = PyUnicode_AsUTF8AndSize(devices[index], &length);
            if (!text)
            {
                return NULL;
            }

            if (!length || memchr(text, 0, (size_t)length))
            {
                PyErr_SetString(PyExc_ValueError, "WASAPI endpoint IDs must be nonempty and contain no NUL.");

                return NULL;
            }
        }
    }

    self->wasapi_exclusive = exclusive;
    self->wasapi_period = (unsigned int)period;
    Py_XSETREF(self->wasapi_input_device, input == Py_None ? NULL : Py_NewRef(input));
    Py_XSETREF(self->wasapi_output_device, output == Py_None ? NULL : Py_NewRef(output));
    Py_RETURN_NONE;
}

static PyObject *
Server_setMidiInputDevice(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyLong_Check(arg))
            self->midi_input = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setMidiOutputDevice(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyLong_Check(arg))
            self->midi_output = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_deactivateMidi(Server *self)
{
    self->midiActive = 0;
    Py_RETURN_NONE;
}

static PyObject *
Server_setSamplingRate(Server *self, PyObject *arg)
{
    if (self->server_booted)
    {
        Server_warning(self, "Can't change sampling rate when the Server is already booted.\n");
        Py_RETURN_NONE;
    }

    if (arg != NULL && PyNumber_Check(arg))
    {
        self->dsp.sampling_rate = PyFloat_AsDouble(arg);
    }
    else
    {
        Server_error(self, "Sampling rate must be a number.\n");
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setNchnls(Server *self, PyObject *arg)
{
    if (self->server_booted)
    {
        Server_warning(self, "Can't change number of channels when the Server is already booted.\n");
        Py_RETURN_NONE;
    }

    if (arg != NULL && PyLong_Check(arg))
    {
        self->nchnls = PyLong_AsLong(arg);
    }
    else
    {
        Server_error(self, "Number of channels must be an integer.\n");
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setIchnls(Server *self, PyObject *arg)
{
    if (self->server_booted)
    {
        Server_warning(self, "Can't change number of input channels when the Server is already booted.\n");
        Py_RETURN_NONE;
    }

    if (arg != NULL && PyLong_Check(arg))
    {
        self->ichnls = PyLong_AsLong(arg);
    }
    else
    {
        Server_error(self, "Number of input channels must be an integer.\n");
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setBufferSize(Server *self, PyObject *arg)
{
    if (self->server_booted)
    {
        Server_warning(self, "Can't change buffer size when the Server is already booted.\n");
        Py_RETURN_NONE;
    }

    if (arg != NULL && PyLong_Check(arg))
    {
        self->dsp.buffer_size = PyLong_AsLong(arg);
    }
    else
    {
        Server_error(self, "Buffer size must be an integer.\n");
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setGlobalDur(Server *self, PyObject *arg)
{
    if (arg != NULL && PyNumber_Check(arg))
    {
        self->globalDur = PyFloat_AsDouble(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setGlobalDel(Server *self, PyObject *arg)
{
    if (arg != NULL && PyNumber_Check(arg))
    {
        self->globalDel = PyFloat_AsDouble(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setDuplex(Server *self, PyObject *arg)
{
    if (self->server_booted)
    {
        Server_warning(self, "Can't change duplex mode when the Server is already booted.\n");
        Py_RETURN_NONE;
    }

    if (arg != NULL)
    {
        if (PyLong_Check(arg))
            self->duplex = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setJackAuto(Server *self, PyObject *args)
{
    int in = 1, out = 1;

    if (! PyArg_ParseTuple(args, "ii", &in, &out))
    {
        Py_RETURN_NONE;
    }

    self->jackautoin = in;
    self->jackautoout = out;

    Py_RETURN_NONE;
}

static PyObject *
Server_setJackAutoConnectInputPorts(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyList_Check(arg))
        {
            Py_XDECREF(self->jackAutoConnectInputPorts);
            self->jackAutoConnectInputPorts = arg;
            Py_INCREF(self->jackAutoConnectInputPorts);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setJackAutoConnectOutputPorts(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyList_Check(arg))
        {
            Py_XDECREF(self->jackAutoConnectOutputPorts);
            self->jackAutoConnectOutputPorts = arg;
            Py_INCREF(self->jackAutoConnectOutputPorts);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setJackAutoConnectMidiInputPort(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyList_Check(arg))
        {
            Py_XDECREF(self->jackAutoConnectMidiInputPort);
            self->jackAutoConnectMidiInputPort = arg;
            Py_INCREF(self->jackAutoConnectMidiInputPort);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setJackAutoConnectMidiOutputPort(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyList_Check(arg))
        {
            Py_XDECREF(self->jackAutoConnectMidiOutputPort);
            self->jackAutoConnectMidiOutputPort = arg;
            Py_INCREF(self->jackAutoConnectMidiOutputPort);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setJackInputPortNames(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyList_Check(arg) || PyUnicode_Check(arg))
        {
            Py_XDECREF(self->jackInputPortNames);
            self->jackInputPortNames = arg;
            Py_INCREF(self->jackInputPortNames);

            jack_input_port_set_names(self);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setJackOutputPortNames(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyList_Check(arg) || PyUnicode_Check(arg))
        {
            Py_XDECREF(self->jackOutputPortNames);
            self->jackOutputPortNames = arg;
            Py_INCREF(self->jackOutputPortNames);

            jack_output_port_set_names(self);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setJackMidiInputPortName(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyUnicode_Check(arg))
        {
            Py_XDECREF(self->jackMidiInputPortName);
            self->jackMidiInputPortName = arg;
            Py_INCREF(self->jackMidiInputPortName);

            jack_midi_input_port_set_name(self);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setJackMidiOutputPortName(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyUnicode_Check(arg))
        {
            Py_XDECREF(self->jackMidiOutputPortName);
            self->jackMidiOutputPortName = arg;
            Py_INCREF(self->jackMidiOutputPortName);

            jack_midi_output_port_set_name(self);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setIsJackTransportSlave(Server *self, PyObject *arg)
{
    if (self->server_booted)
    {
        Server_warning(self, "Can't change isJackTransportSlave mode when the Server is already booted.\n");
        Py_RETURN_NONE;
    }

    if (arg != NULL)
    {
        if (PyLong_Check(arg))
            self->isJackTransportSlave = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setGlobalSeed(Server *self, PyObject *arg)
{
    self->globalSeed = 0;

    if (arg != NULL && PyLong_Check(arg))
    {
        self->globalSeed = (int)PyLong_AsLong(arg);
        self->globalSeed = self->globalSeed > 0 ? self->globalSeed : 0;
    }

    Py_RETURN_NONE;
}

int
Server_generateSeed(Server *self, int oid)
{
    unsigned int curseed, count, mult, ltime;

    PyoModuleState *state = PyoState_Get();

    if (state == NULL || oid < 0 || oid >= PYO_NUM_RND_OBJS)
        return -1;

    count = ++state->rnd_objs_count[oid];
    mult = rnd_objs_mult[oid];

    if (self->globalSeed > 0)
    {
        curseed = (self->globalSeed + count * mult) % PYO_RAND_MAX;
    }
    else
    {
        ltime = (unsigned int)time(NULL);
        curseed = (ltime * ltime + count * mult) % PYO_RAND_MAX;
    }

    state->rand_seed = curseed;

    return 0;
}

static PyObject *
Server_setAmp(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        int check = PyNumber_Check(arg);

        if (check)
        {
            self->dsp.amp = PyFloat_AsDouble(arg);

            if (self->dsp.amp != 0.0)
                self->resetAmp = self->dsp.amp;
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setAmpCallable(Server *self, PyObject *arg)
{
    int i;

    ASSERT_ARG_NOT_NULL

    Py_XDECREF(self->GUI);
    self->GUI = arg;
    Py_INCREF(self->GUI);

    self->lastRms = (float *)PyMem_RawRealloc(self->lastRms, self->nchnls * sizeof(float));

    for (i = 0; i < self->nchnls; i++)
    {
        self->lastRms[i] = 0.0;
    }

    for (i = 1; i < 100; i++)
    {
        if ((self->dsp.buffer_size * i / self->dsp.sampling_rate) > 0.045)
        {
            self->numPass = i;
            break;
        }
    }

    self->gcount = 0;
    self->withGUI = 1;

    Py_RETURN_NONE;
}

static PyObject *
Server_setTimeCallable(Server *self, PyObject *arg)
{
    int i;

    ASSERT_ARG_NOT_NULL

    Py_XDECREF(self->TIME);
    self->TIME = arg;
    Py_INCREF(self->TIME);

    for (i = 1; i < 100; i++)
    {
        if ((self->dsp.buffer_size * i / self->dsp.sampling_rate) > 0.06)
        {
            self->timePass = i;
            break;
        }
    }

    self->tcount = 0;
    self->withTIME = 1;

    Py_RETURN_NONE;
}

static PyObject *
Server_setCallback(Server *self, PyObject *arg)
{
    ASSERT_ARG_NOT_NULL

    Py_XDECREF(self->CALLBACK);
    self->CALLBACK = arg;
    Py_INCREF(self->CALLBACK);

    Py_RETURN_NONE;
}

static PyObject *
Server_setVerbosity(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyLong_Check(arg))
        {
            self->verbosity = PyLong_AsLong(arg);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_setStartOffset(Server *self, PyObject *arg)
{
    if (arg != NULL)
    {
        if (PyNumber_Check(arg))
        {
            self->startoffset = PyFloat_AsDouble(arg);
        }
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_allowMicrosoftMidiDevices(Server *self)
{
    self->allowMMMapper = 1;
    Py_RETURN_NONE;
}

/*******************************************/
/** Server shutdown / boot / start / stop **/
/*******************************************/

PyObject *
Server_shutdown(Server *self)
{
    int i, ret = -1;
    PyGILState_STATE s = 0;

    if (self->audio_be_type == PyoPortaudio && Server_pa_in_callback(self))
    {
        PyErr_SetString(PyExc_RuntimeError, "Shut down PortAudio from the control thread, outside audio callbacks.");

        return NULL;
    }

    if (self->audio_be_type == PyoAsio && Server_asio_in_callback(self))
    {
        PyErr_SetString(PyExc_RuntimeError, "Shut down ASIO from the control thread, outside audio callbacks.");

        return NULL;
    }

    if (self->audio_be_type == PyoWasapi && Server_wasapi_in_callback(self))
    {
        PyErr_SetString(PyExc_RuntimeError, "Shut down WASAPI from the control thread, outside audio callbacks.");

        return NULL;
    }

    if (self->server_booted == 0)
    {
        Server_error(self, "The Server must be booted!\n");
        Py_RETURN_NONE;
    }

    if (self->server_started == 1)
    {
        Server_stop((Server *)self);
    }

    if (self->recfile)
    {
        self->record = 0;
        asig_status close_status = Server_close_recording(self);
        if (close_status != ASIG_OK)
        {
            Server_error(self, "Soundfile finalization failed during shutdown.\n");
        }
    }

    {
        PyoModuleState *state = PyoState_Get();
        if (state != NULL)
        {
            for (i = 0; i < PYO_NUM_RND_OBJS; i++)
            {
                state->rnd_objs_count[i] = 0;
            }
            state->rand_seed = 1u;
        }
    }

    switch (self->midi_be_type)
    {
        case PyoPortmidi:
            if (self->withPortMidi == 1 || self->withPortMidiOut == 1)
                ret = Server_pm_deinit(self);

            break;

        default:
            break;
    }

    switch (self->audio_be_type)
    {
        case PyoPortaudio:
            ret = Server_pa_deinit(self);
            break;

        case PyoCoreaudio:
            ret = Server_coreaudio_deinit(self);
            break;

        case PyoPulseAudio:
            ret = Server_pulse_deinit(self);
            break;

        case PyoWasapi:
            ret = Server_wasapi_deinit(self);
            break;

        case PyoAsio:
            ret = Server_asio_deinit(self);
            break;

        case PyoJack:
            ret = Server_jack_deinit(self);
            break;

        case PyoOffline:
            ret = Server_offline_deinit(self);
            break;

        case PyoOfflineNB:
            ret = Server_offline_deinit(self);
            break;

        case PyoEmbedded:
            ret = Server_embedded_deinit(self);
            break;

        case PyoManual:
            ret = Server_manual_deinit(self);
            break;
    }

    self->server_booted = 0;
    self->capture_input.data = NULL;

    if (ret < 0)
    {
        Server_error(self, "Error closing audio backend.\n");
    }

    /* Cleaning list of audio streams.
       Note: Grabbing the GIL crashes embedded servers. */
    if (self->audio_be_type != PyoEmbedded)
    {
        s = PyGILState_Ensure();
    }

    asig_server_clear(&self->dsp);
    if (PyList_Size(self->streams) > 0)
    {
        for (i = PyList_Size(self->streams); i > 0; i--)
        {
            PySequence_DelItem(self->streams, i - 1);
        }
    }

    self->dsp.stream_count = 0;

    if (self->audio_be_type != PyoEmbedded)
    {
        PyGILState_Release(s);
    }

    Py_RETURN_NONE;
}

PyObject *
Server_boot(Server *self, PyObject *arg)
{
    int i, audioerr = 0, midierr = 0;

    if (self->server_booted == 1)
    {
        Server_error(self, "Server already booted!\n");
        Py_RETURN_NONE;
    }

    self->server_started = 0;
    self->dsp.stream_count = 0;
    self->dsp.elapsed_samples = 0;

    int needNewBuffer = 0;

    if (arg != NULL && PyBool_Check(arg))
    {
        needNewBuffer = PyObject_IsTrue(arg);
    }
    else
    {
        Server_error(self, "The argument to set for a new buffer must be a boolean.\n");
    }

    Server_debug(self, "Streams list size at Server boot (must always be 0) = %d\n",
                 PyList_Size(self->streams));

    switch (self->audio_be_type)
    {
        case PyoPortaudio:
            audioerr = Server_pa_init(self);

            if (audioerr < 0)
            {
                Server_pa_deinit(self);

                if (audioerr == -10)
                    Server_error(self, "Pyo built without Portaudio support\n");
            }

            break;

        case PyoPulseAudio:
            audioerr = Server_pulse_init(self);
            if (audioerr < 0)
            {
                Server_pulse_deinit(self);
                if (audioerr == -10)
                {
                    Server_error(self, "Pyo built without PulseAudio support; rebuild with --use-pulseaudio.\n");
                }
            }

            break;

        case PyoAsio:
            audioerr = Server_asio_init(self);
            if (audioerr < 0)
            {
                Server_asio_deinit(self);
                if (audioerr == -10)
                {
                    Server_error(self, "Pyo built without native ASIO support; rebuild with --use-asio.\n");
                }
            }

            break;

        case PyoWasapi:
            audioerr = Server_wasapi_init(self);
            if (audioerr < 0)
            {
                Server_wasapi_deinit(self);
                if (audioerr == -10)
                {
                    Server_error(self, "Pyo built without native WASAPI support; use a Windows WASAPI build.\n");
                }
            }

            break;

        case PyoJack:
            audioerr = Server_jack_init(self);

            if (audioerr < 0)
            {
                Server_jack_deinit(self);

                if (audioerr == -10)
                    Server_error(self, "Pyo built without Jack support\n");
            }

            break;

        case PyoCoreaudio:
            audioerr = Server_coreaudio_init(self);

            if (audioerr < 0)
            {
                Server_coreaudio_deinit(self);

                if (audioerr == -10)
                    Server_error(self, "Pyo built without Coreaudio support\n");
            }

            break;

        case PyoOffline:
            audioerr = Server_offline_init(self);

            if (audioerr < 0)
            {
                Server_offline_deinit(self);
            }

            break;

        case PyoOfflineNB:
            audioerr = Server_offline_init(self);

            if (audioerr < 0)
            {
                Server_offline_deinit(self);
            }

            break;

        case PyoEmbedded:
            audioerr = Server_embedded_init(self);

            if (audioerr < 0)
            {
                Server_embedded_deinit(self);
            }

            break;

        case PyoManual:
            audioerr = Server_manual_init(self);

            if (audioerr < 0)
            {
                Server_manual_deinit(self);
            }

            break;
    }

    if (audioerr != 0)
    {
        self->server_booted = 0;
        Server_error(self, "Server not booted.\n");
        if (PyErr_Occurred())
        {
            return NULL;
        }

        Py_RETURN_NONE;
    }

    asig_status dsp_status = asig_server_configure(
        &self->dsp,
        self->dsp.sampling_rate,
        self->dsp.buffer_size,
        self->nchnls
    );

    if (dsp_status != ASIG_OK) {
        /* Shut down any initialized backend before propagating failure. */
        self->server_booted = 1;

        PyObject *shutdown_result = Server_shutdown(self);
        Py_XDECREF(shutdown_result);

        if (dsp_status == ASIG_OUT_OF_MEMORY)
            PyErr_NoMemory();
        else
            PyErr_SetString(PyExc_ValueError, "Invalid DSP server configuration.");

        return NULL;
    }

    if (!asig_input_buffer_size_is_valid(self->dsp.buffer_size, self->ichnls) ||
        self->ichnls > INT_MAX / self->dsp.buffer_size ||
        (!needNewBuffer && (!self->input_buffer || !self->output_buffer ||
            self->capture_input.frames != self->dsp.buffer_size ||
            self->capture_input.channels != self->ichnls)))
    {
        self->server_booted = 1;
        PyObject *shutdown_result = Server_shutdown(self);
        Py_XDECREF(shutdown_result);
        PyErr_SetString(PyExc_ValueError, "Invalid capture dimensions or incompatible retained input buffer.");

        return NULL;
    }

    if (needNewBuffer == 1)
    {
        /* Must allocate buffer after initializing the audio backend in case parameters change there */
        asig_input_buffer_clear(&self->capture_input);
        if (self->input_buffer)
        {
            PyMem_RawFree(self->input_buffer);
        }

        size_t input_samples = (size_t)self->dsp.buffer_size * self->ichnls;
        self->input_buffer = PyMem_RawMalloc((input_samples ? input_samples : 1) * sizeof(MYFLT));

        if (self->output_buffer)
        {
            PyMem_RawFree(self->output_buffer);
        }

        self->output_buffer = (float *)PyMem_RawMalloc(self->dsp.buffer_size * self->nchnls * sizeof(float));
    }

    if (!self->input_buffer || !self->output_buffer)
    {
        self->server_booted = 1;
        PyObject *shutdown_result = Server_shutdown(self);
        Py_XDECREF(shutdown_result);
        PyErr_NoMemory();

        return NULL;
    }

    asig_input_buffer_set(
        &self->capture_input,
        self->input_buffer,
        self->dsp.buffer_size,
        self->ichnls
    );

    for (i = 0; i < self->dsp.buffer_size * self->ichnls; i++)
    {
        self->input_buffer[i] = 0.0;
    }

    for (i = 0; i < self->dsp.buffer_size * self->nchnls; i++)
    {
        self->output_buffer[i] = 0.0;
    }

    if (audioerr == 0)
    {
        self->server_booted = 1;
    }
    else
    {
        self->server_booted = 0;
        Server_error(self, "\nServer not booted.\n");
    }

    if (self->audio_be_type != PyoOffline &&
        self->audio_be_type != PyoOfflineNB &&
        self->audio_be_type != PyoEmbedded &&
        self->audio_be_type != PyoManual)
    {
        switch (self->midi_be_type)
        {
            case PyoPortmidi:
                midierr = Server_pm_init(self);

                if (midierr < 0)
                {
                    Server_pm_deinit(self);

                    if (midierr == -10)
                        Server_error(self, "Pyo built without Portmidi support\n");
                }

                break;

            case PyoJackMidi:

                /* Initialized inside the jack audio backend. */
                if (self->audio_be_type != PyoJack)
                {
                    Server_error(self, "To use jack midi, you must also use jack as the audio backend.\n");
                }

                break;
        }
    }

    Py_RETURN_NONE;
}

PyObject *
Server_start(Server *self)
{
    int err = -1;

    if (self->server_started == 1)
    {
        Server_warning(self, "Server already started!\n");
        Py_RETURN_NONE;
    }

    if (self->server_booted == 0)
    {
        Server_warning(self, "The Server must be booted before calling the start method!\n");
        Py_RETURN_NONE;
    }

    Server_debug(self, "Number of streams at Server start = %d\n", self->dsp.stream_count);

    self->server_stopped = 0;
    self->server_started = 1;
    self->dsp.time_step = (int)(0.005 * self->dsp.sampling_rate);
    if (self->dsp.time_step < 1)
        self->dsp.time_step = 1;

    if (self->startoffset > 0.0)
    {
        Server_message(self, "Rendering %.2f seconds offline...\n", self->startoffset);
        int numBlocks = ceil(self->startoffset * self->dsp.sampling_rate / self->dsp.buffer_size);
        self->dsp.last_amp = 1.0;
        self->dsp.amp = 0.0;

        while (numBlocks-- > 0)
        {
            offline_process_block((Server *) self);
        }

        Server_message(self, "Offline rendering completed. Start realtime processing.\n");
        self->startoffset = 0.0;
    }

    self->dsp.amp = self->resetAmp;

    switch (self->audio_be_type)
    {
        case PyoPortaudio:
            err = Server_pa_start(self);
            break;

        case PyoCoreaudio:
            err = Server_coreaudio_start(self);
            break;

        case PyoPulseAudio:
            err = Server_pulse_start(self);
            break;

        case PyoWasapi:
            err = Server_wasapi_start(self);
            break;

        case PyoAsio:
            err = Server_asio_start(self);
            break;

        case PyoJack:
            err = Server_jack_start(self);
            break;

        case PyoOffline:
            err = Server_offline_start(self);
            break;

        case PyoOfflineNB:
            err = Server_offline_nb_start(self);
            break;

        case PyoEmbedded:
            err = Server_embedded_start(self);
            break;

        case PyoManual:
            err = Server_manual_start(self);
            break;
    }

    if (err)
    {
        if (self->audio_be_type == PyoWasapi || self->audio_be_type == PyoAsio)
        {
            self->server_started = 0;
        }

        Server_error(self, "Error starting server.\n");
        if (self->audio_be_type == PyoOffline)
        {
            asig_soundfile error = {0};
            error.status = self->rec_status != ASIG_OK ? self->rec_status : self->rec_start_status;
            PyErr_SetString(PyExc_OSError, asig_soundfile_error(&error));
            return NULL;
        }
    }

    if (self->withGUI && PyObject_HasAttrString((PyObject *)self->GUI, "setStartButtonState"))
        PYO_CALL_METHOD(self->GUI, "setStartButtonState", "i", 1);

    Py_RETURN_NONE;
}

PyObject *
Server_stop(Server *self)
{
    int err = 0;

    if (self->server_started == 0)
    {
        Server_warning(self, "The Server must be started!\n");
        Py_RETURN_NONE;
    }

    switch (self->audio_be_type)
    {
        case PyoPortaudio:
            err = Server_pa_stop(self);
            break;

        case PyoCoreaudio:
            err = Server_coreaudio_stop(self);
            break;

        case PyoPulseAudio:
            err = Server_pulse_stop(self);
            break;

        case PyoWasapi:
            err = Server_wasapi_stop(self);
            break;

        case PyoAsio:
            err = Server_asio_stop(self);
            break;

        case PyoJack:
            err = Server_jack_stop(self);
            break;

        case PyoOffline:
            err = Server_offline_stop(self);
            break;

        case PyoOfflineNB:
            err = Server_offline_stop(self);
            break;

        case PyoEmbedded:
            err = Server_embedded_stop(self);
            break;

        case PyoManual:
            err = Server_manual_stop(self);
            break;
    }

    if (err != 0)
    {
        Server_error(self, "Error stopping server.\n");
    }
    else
    {
        self->server_stopped = 1;
        self->server_started = 0;
    }

    if (self->withGUI && PyObject_HasAttrString((PyObject *)self->GUI, "setStartButtonState"))
        PYO_CALL_METHOD(self->GUI, "setStartButtonState", "i", 0);

    Py_RETURN_NONE;
}

static PyObject *
Server_recordOptions(Server *self, PyObject *args, PyObject *kwds)
{
    //Py_ssize_t psize;
    static char *kwlist[] = {"dur", "filename", "fileformat", "sampletype", "quality", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "d|siid", kwlist, &self->recdur, &self->recpath, &self->recformat, &self->rectype, &self->recquality))
    {
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_start_rec(Server *self, PyObject *args, PyObject *kwds)
{
    Py_ssize_t psize;
    char *filename = NULL;

    static char *kwlist[] = {"filename", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "|s#", kwlist, &filename, &psize))
    {
        return PyLong_FromLong(-1);
    }

    if (Server_start_rec_internal(self, filename) < 0)
    {
        asig_soundfile error = {0};
        error.status = self->rec_start_status;
        PyErr_SetString(PyExc_OSError, asig_soundfile_error(&error));
        return NULL;
    }

    Py_RETURN_NONE;
}

int Server_start_rec_internal(Server *self, char *filename)
{
    const char *path = filename ? filename : self->recpath;
    if (self->recformat < 0 || self->recformat > 7 || self->rectype < 0 || self->rectype > 6 ||
        !isfinite(self->recquality) || self->recquality < 0 || self->recquality > 1 ||
        self->dsp.sampling_rate <= 0 || self->dsp.sampling_rate > INT_MAX)
    {
        self->rec_start_status = ASIG_INVALID_ARGUMENT;
        return -1;
    }

    asig_soundfile_info info = {0};
    info.sample_rate = (int)self->dsp.sampling_rate;
    info.channels = self->nchnls;
    switch (self->recformat)
    {
        case 0:
            info.format = ASIG_FORMAT_WAV;
            break;

        case 1:
            info.format = ASIG_FORMAT_AIFF;
            break;

        case 2:
            info.format = ASIG_FORMAT_AU;
            break;

        case 3:
            info.format = ASIG_FORMAT_RAW;
            break;

        case 4:
            info.format = ASIG_FORMAT_SD2;
            break;

        case 5:
            info.format = ASIG_FORMAT_FLAC;
            break;

        case 6:
            info.format = ASIG_FORMAT_CAF;
            break;

        case 7:
            info.format = ASIG_FORMAT_OGG | ASIG_FORMAT_VORBIS;
            break;
    }

    if (self->recformat != 7)
    {
        switch (self->rectype)
        {
            case 0:
                info.format = info.format | ASIG_FORMAT_PCM_16;
                break;

            case 1:
                info.format = info.format | ASIG_FORMAT_PCM_24;
                break;

            case 2:
                info.format = info.format | ASIG_FORMAT_PCM_32;
                break;

            case 3:
                info.format = info.format | ASIG_FORMAT_FLOAT;
                break;

            case 4:
                info.format = info.format | ASIG_FORMAT_DOUBLE;
                break;

            case 5:
                info.format = info.format | ASIG_FORMAT_ULAW;
                break;

            case 6:
                info.format = info.format | ASIG_FORMAT_ALAW;
                break;
        }
    }

    asig_soundfile *file = PyMem_RawCalloc(1, sizeof(*file));
    if (!file)
    {
        self->rec_start_status = ASIG_OUT_OF_MEMORY;
        return -1;
    }

    self->rec_start_status = asig_soundfile_open(file, path, ASIG_SOUNDFILE_WRITE, &info, NULL);
    if (self->rec_start_status == ASIG_OK && (self->recformat == 5 || self->recformat == 7))
    {
        self->rec_start_status = asig_soundfile_set_quality(file, self->recquality);
    }

    if (self->rec_start_status != ASIG_OK)
    {
        Server_error(self, "Cannot open recording file: %s\n", asig_soundfile_error(file));
        asig_soundfile_close(file);
        PyMem_RawFree(file);
        return -1;
    }

    asig_status previous_status = self->recfile ? Server_close_recording(self) : ASIG_OK;
    if (previous_status != ASIG_OK)
    {
        asig_soundfile_close(file);
        PyMem_RawFree(file);
        self->record = 0;
        self->rec_start_status = previous_status;
        return -1;
    }

    self->recfile = file;
    self->rec_status = ASIG_OK;
    self->record = 1;

    return 0;
}

static PyObject *
Server_stop_rec(Server *self, PyObject *args)
{
    self->record = 0;
    asig_status close_status = Server_close_recording(self);

    if (close_status != ASIG_OK)
    {
        PyErr_SetString(PyExc_OSError, "Soundfile finalization failed.");
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_addStream(Server *self, PyObject *args)
{
    Stream *stream;
    if (!PyArg_ParseTuple(args, "O", &stream))
        return NULL;

    if (!PyObject_TypeCheck((PyObject *)stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM))) {
        PyErr_SetString(PyExc_TypeError, "Expected a Stream object.");
        return NULL;
    }

    if (!stream->core || !stream->object || !stream->funcptr)
    {
        PyErr_SetString(PyExc_ValueError, "Cannot register an unbound or detached Stream.");
        return NULL;
    }

    /* Reserve first; an allocation failure must leave both registries intact. */
    if (self->dsp.stream_count == INT_MAX) {
        PyErr_SetString(PyExc_OverflowError, "Too many streams.");
        return NULL;
    }

    size_t capacity = (size_t)self->dsp.stream_count + 1;
    if (capacity > self->dsp.capacity) {
        capacity = self->dsp.capacity ? self->dsp.capacity * 2 : 16;
        if (capacity > INT_MAX)
            capacity = INT_MAX;
        if (asig_server_reserve(&self->dsp, capacity) != ASIG_OK)
            return PyErr_NoMemory();
    }

    /* Validate uniqueness before Python ownership changes. */
    for (int i = 0; i < self->dsp.stream_count; ++i) {
        if (self->dsp.streams[i] == stream->core) {
            PyErr_SetString(PyExc_ValueError, "Stream already registered.");
            return NULL;
        }
    }

    if (PyList_Append(self->streams, (PyObject *)stream) < 0)
        return NULL;

    asig_status status = asig_server_add(&self->dsp, stream->core);
    if (status != ASIG_OK) {
        PySequence_DelItem(self->streams, PyList_GET_SIZE(self->streams) - 1);
        PyErr_SetString(PyExc_ValueError, "Stream belongs to another server or has no available ID.");
        return NULL;
    }

    Server_debug(self, "Added stream id %d\n", Stream_getStreamId(stream));

    Py_RETURN_NONE;
}

PyObject *
Server_removeStream(Server *self, int id)
{
    PyGILState_STATE gil = 0;

    if (self->audio_be_type != PyoEmbedded)
        gil = PyGILState_Ensure();

    if (self->streams != NULL) {
        for (int i = 0; i < self->dsp.stream_count; ++i) {
            Stream *stream = (Stream *)PyList_GetItem(self->streams, i);
            if (stream && Stream_getStreamId(stream) == id) {
                /* Remove borrowed state before decref can free its owner. */
                asig_server_remove(&self->dsp, stream->core);

                if (PySequence_DelItem(self->streams, i) < 0)
                    PyErr_Print();

                break;
            }
        }
    }
    if (self->audio_be_type != PyoEmbedded)
        PyGILState_Release(gil);

    Py_RETURN_NONE;
}

PyObject *
Server_changeStreamPosition(Server *self, PyObject *args)
{
    Stream *reference, *stream;
    if (!PyArg_ParseTuple(args, "OO", &reference, &stream))
        return NULL;

    if (!PyObject_TypeCheck((PyObject *)stream, PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM)) ||
        !PyObject_TypeCheck((PyObject *)reference, PyoType_GetCurrent(PYO_RUNTIME_TYPE_STREAM))) {
        PyErr_SetString(PyExc_TypeError, "Expected Stream objects.");
        return NULL;
    }

    int from = -1, to = -1;
    for (int i = 0; i < self->dsp.stream_count; ++i) {
        if (self->dsp.streams[i] == stream->core)
            from = i;
        if (self->dsp.streams[i] == reference->core)
            to = i;
    }

    if (from < 0 || to < 0) {
        PyErr_SetString(PyExc_ValueError, "Both streams must belong to this server.");
        return NULL;
    }

    if (from == to)
        to = self->dsp.stream_count; /* Legacy self-reference appends. */
    /* Reorder list slots directly: no allocation, decref or finalizer while the
     * Python and C registries temporarily have different orders. */
    PyObject *item = PyList_GET_ITEM(self->streams, from);

    if (from < to) {
        for (int i = from; i < to - 1; ++i)
            PyList_SET_ITEM(self->streams, i, PyList_GET_ITEM(self->streams, i + 1));
        PyList_SET_ITEM(self->streams, to - 1, item);
    } else {
        for (int i = from; i > to; --i)
            PyList_SET_ITEM(self->streams, i, PyList_GET_ITEM(self->streams, i - 1));
        PyList_SET_ITEM(self->streams, to, item);
    }

    asig_server_move_before(&self->dsp, stream->core, reference->core);
    Py_RETURN_NONE;
}

void pyoGetMidiEvents(Server *self)
{
    switch (self->midi_be_type)
    {
        case PyoPortmidi:
            if (self->withPortMidi == 1)
            {
                portmidiGetEvents(self);
            }

            break;

        case PyoJackMidi:

        /* Handled inside jack audio callback! */
        default:
            break;
    }
}

PyObject *
Server_noteout(Server *self, PyObject *args)
{
    int pit, vel, chan;
    PyoMidiTimestamp timestamp;

    if (! PyArg_ParseTuple(args, "iiil", &pit, &vel, &chan, &timestamp))
        return PyLong_FromLong(-1);

    switch (self->midi_be_type)
    {
        case PyoPortmidi:
            if (self->withPortMidiOut)
            {
                pm_noteout(self, pit, vel, chan, timestamp);
            }

            break;

        case PyoJackMidi:
            jack_noteout(self, pit, vel, chan, timestamp);
            break;

        default:
            break;
    }

    Py_RETURN_NONE;
}

PyObject *
Server_afterout(Server *self, PyObject *args)
{
    int pit, vel, chan;
    PyoMidiTimestamp timestamp;

    if (! PyArg_ParseTuple(args, "iiil", &pit, &vel, &chan, &timestamp))
        return PyLong_FromLong(-1);

    switch (self->midi_be_type)
    {
        case PyoPortmidi:
            if (self->withPortMidiOut)
            {
                pm_afterout(self, pit, vel, chan, timestamp);
            }

            break;

        case PyoJackMidi:
            jack_afterout(self, pit, vel, chan, timestamp);
            break;

        default:
            break;
    }

    Py_RETURN_NONE;
}

PyObject *
Server_ctlout(Server *self, PyObject *args)
{
    int ctlnum, value, chan;
    PyoMidiTimestamp timestamp;

    if (! PyArg_ParseTuple(args, "iiil", &ctlnum, &value, &chan, &timestamp))
        return PyLong_FromLong(-1);

    switch (self->midi_be_type)
    {
        case PyoPortmidi:
            if (self->withPortMidiOut)
            {
                pm_ctlout(self, ctlnum, value, chan, timestamp);
            }

            break;

        case PyoJackMidi:
            jack_ctlout(self, ctlnum, value, chan, timestamp);
            break;

        default:
            break;
    }

    Py_RETURN_NONE;
}

PyObject *
Server_programout(Server *self, PyObject *args)
{
    int value, chan;
    PyoMidiTimestamp timestamp;

    if (! PyArg_ParseTuple(args, "iil", &value, &chan, &timestamp))
        return PyLong_FromLong(-1);

    switch (self->midi_be_type)
    {
        case PyoPortmidi:
            if (self->withPortMidiOut)
            {
                pm_programout(self, value, chan, timestamp);
            }

            break;

        case PyoJackMidi:
            jack_programout(self, value, chan, timestamp);
            break;

        default:
            break;
    }

    Py_RETURN_NONE;
}

PyObject *
Server_pressout(Server *self, PyObject *args)
{
    int value, chan;
    PyoMidiTimestamp timestamp;

    if (! PyArg_ParseTuple(args, "iil", &value, &chan, &timestamp))
        return PyLong_FromLong(-1);

    switch (self->midi_be_type)
    {
        case PyoPortmidi:
            if (self->withPortMidiOut)
            {
                pm_pressout(self, value, chan, timestamp);
            }

            break;

        case PyoJackMidi:
            jack_pressout(self, value, chan, timestamp);
            break;

        default:
            break;
    }

    Py_RETURN_NONE;
}

PyObject *
Server_bendout(Server *self, PyObject *args)
{
    int value, chan;
    PyoMidiTimestamp timestamp;

    if (! PyArg_ParseTuple(args, "iil", &value, &chan, &timestamp))
        return PyLong_FromLong(-1);

    switch (self->midi_be_type)
    {
        case PyoPortmidi:
            if (self->withPortMidiOut)
            {
                pm_bendout(self, value, chan, timestamp);
            }

            break;

        case PyoJackMidi:
            jack_bendout(self, value, chan, timestamp);
            break;

        default:
            break;
    }

    Py_RETURN_NONE;
}

PyObject *
Server_sysexout(Server *self, PyObject *args)
{
    unsigned char *msg;
    Py_ssize_t size;
    PyoMidiTimestamp timestamp;

    if (! PyArg_ParseTuple(args, "s#l", &msg, &size, &timestamp))
        return PyLong_FromLong(-1);

    if (self->withPortMidiOut)
    {
        switch (self->midi_be_type)
        {
            case PyoPortmidi:
                pm_sysexout(self, msg, (size_t)size, timestamp);
                break;

            default:
                break;
        }
    }

    Py_RETURN_NONE;
}

PyObject *
Server_makenote(Server *self, PyObject *args)
{
    int pit, vel, dur, chan;

    if (! PyArg_ParseTuple(args, "iiii", &pit, &vel, &dur, &chan))
        return PyLong_FromLong(-1);

    switch (self->midi_be_type)
    {
        case PyoPortmidi:
            if (self->withPortMidiOut)
            {
                pm_makenote(self, pit, vel, dur, chan);
            }

            break;

        case PyoJackMidi:
            jack_makenote(self, pit, vel, dur, chan);
            break;

        default:
            break;
    }

    Py_RETURN_NONE;
}

MYFLT *
Server_getInputBuffer(Server *self)
{
    return (MYFLT *)self->input_buffer;
}

/* Publish current host event metadata, including events injected by earlier callbacks in this block. */
const asig_midi_input *Server_getMidiInput(Server *self)
{
    self->midi_input_block.events = self->midiEvents;
    self->midi_input_block.capacity = PYO_MIDI_EVENT_CAPACITY;
    self->midi_input_block.count = self->midi_count < 0 ? 0 : (size_t)self->midi_count;
    self->midi_input_block.timestamp_offset = self->midi_time_offset;
    self->midi_input_block.elapsed_samples = self->dsp.elapsed_samples;
    self->midi_input_block.sample_offsets = self->withJackMidi;

    return &self->midi_input_block;
}

PyoMidiEvent *
Server_getMidiEventBuffer(Server *self)
{
    return (PyoMidiEvent *)self->midiEvents;
}

int
Server_getMidiEventCount(Server *self)
{
    return self->midi_count;
}

long
Server_getMidiTimeOffset(Server *self)
{
    return self->midi_time_offset;
}

unsigned long Server_getElapsedTime(Server *self)
{
    return self->dsp.elapsed_samples;
}

static PyObject *
Server_addMidiEvent(Server *self, PyObject *args)
{
    int status, data1, data2;
    PyoMidiEvent buffer;

    if (! PyArg_ParseTuple(args, "iii", &status, &data1, &data2))
        return PyLong_FromLong(-1);

    if (self->midi_count >= PYO_MIDI_EVENT_CAPACITY)
    {
        PyErr_SetString(PyExc_BufferError, "Server MIDI event buffer is full.");
        return NULL;
    }

    buffer.timestamp = 0;
    buffer.message = PyoMidi_Message(status, data1, data2);
    self->midiEvents[self->midi_count++] = buffer;
    Py_RETURN_NONE;
}

int
Server_getCurrentResamplingFactor(Server *self)
{
    return asig_server_get_resampling(&self->dsp);
}

int
Server_getLastResamplingFactor(Server *self)
{
    return asig_server_get_last_resampling(&self->dsp);
}

static PyObject *
Server_getSamplingRate(Server *self)
{
    return PyFloat_FromDouble(asig_server_get_sample_rate(&self->dsp));
}

static PyObject *
Server_getNchnls(Server *self)
{
    return PyLong_FromLong(self->nchnls);
}

static PyObject *
Server_getIchnls(Server *self)
{
    return PyLong_FromLong(self->ichnls);
}

static PyObject *
Server_getGlobalSeed(Server *self)
{
    return PyLong_FromLong(self->globalSeed);
}

static PyObject *
Server_getBufferSize(Server *self)
{
    return PyLong_FromLong(asig_server_get_buffer_size(&self->dsp));
}

static PyObject *
Server_getGlobalDur(Server *self)
{
    return PyFloat_FromDouble(self->globalDur);
}

static PyObject *
Server_getGlobalDel(Server *self)
{
    return PyFloat_FromDouble(self->globalDel);
}

static PyObject *
Server_beginResamplingBlock(Server *self, PyObject *arg)
{
    long factor = PyLong_AsLong(arg);

    if (PyErr_Occurred())
        return NULL;

    if (factor < INT_MIN || factor > INT_MAX ||
        asig_server_begin_resampling(&self->dsp, (int)factor) != ASIG_OK) {
        PyErr_SetString(PyExc_ValueError, "Resampling factor must be a representable power of two with a nonempty buffer.");
        return NULL;
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_endResamplingBlock(Server *self)
{
    asig_server_end_resampling(&self->dsp);
    Py_RETURN_NONE;
}

static PyObject *
Server_getIsStarted(Server *self)
{
    return PyLong_FromLong(self->server_started);
}

static PyObject *
Server_getIsBooted(Server *self)
{
    return PyLong_FromLong(self->server_booted);
}

static PyObject *
Server_getMidiActive(Server *self)
{
    return PyLong_FromLong(self->withPortMidi);
}

static PyObject *
Server_getStreams(Server *self)
{
    Py_INCREF(self->streams);
    return self->streams;
}

static PyObject *
Server_setServer(Server *self)
{
    PyoModuleState *state = PyoState_Get();

    if (state == NULL)
    {
        PyErr_SetString(PyExc_RuntimeError, "pyo module state is unavailable.");
        return NULL;
    }

    state->current_server_id = self->thisServerID;
    return PyLong_FromLong(state->current_server_id);
}


static PyObject *
Server_getInputAddr(Server *self)
{
    char address[32];
    sprintf(address, "%p", &self->input_buffer[0]);
    return PyUnicode_FromString(address);
}


static PyObject *
Server_getOutputAddr(Server *self)
{
    char address[32];
    sprintf(address, "%p", &self->output_buffer[0]);
    return PyUnicode_FromString(address);
}

static PyObject *
Server_getServerID(Server *self)
{
    return PyLong_FromLong(self->thisServerID);
}

static PyObject *
Server_getServerAddr(Server *self)
{
    char address[32];
    sprintf(address, "%p", self);
    return PyUnicode_FromString(address);
}

void
Server_getThisServer(int id, Server *server)
{
    PyoModuleState *state = PyoState_Get();

    if (state != NULL && id >= 0 && id < MAX_NBR_SERVER)
        server = state->servers[id];
    else
        server = NULL;
}

/*
static PyObject *
Server_getThisServerFunc(Server *self)
{
    char address[32];
    sprintf(address, "%p", &Server_getThisServer);
    return PyUnicode_FromString(address);
}
*/

static PyObject *
Server_getEmbedICallbackAddr(Server *self)
{
    char address[32];
    sprintf(address, "%p", &Server_embedded_i_start);
    return PyUnicode_FromString(address);
}

static PyObject *
Server_getCurrentTime(Server *self)
{
    int hours, minutes, seconds, milliseconds;
    float sr = self->dsp.sampling_rate;
    double sampsToSecs;
    char curtime[36];

    sampsToSecs = (double)(self->dsp.elapsed_samples / sr);
    seconds = (int)sampsToSecs;
    milliseconds = (int)((sampsToSecs - seconds) * 1000);
    minutes = seconds / 60;
    hours = minutes / 60;
    minutes = minutes % 60;
    seconds = seconds % 60;
    sprintf(curtime, "%02d : %02d : %02d : %03d", hours, minutes, seconds, milliseconds);
    return PyUnicode_FromString(curtime);
}

static PyObject *
Server_getCurrentTimeInSamples(Server *self)
{
    return PyLong_FromLong(self->dsp.elapsed_samples);
}

static PyObject *
Server_getCurrentAmp(Server *self)
{
    PyObject *amplist;
    float rms[self->nchnls];
    int i;
    asig_server_peak_squared(self->output_buffer, self->dsp.buffer_size, self->nchnls, rms);

    amplist = PyTuple_New(self->nchnls);

    for (i = 0; i < self->nchnls; i++)
    {
        PyTuple_SET_ITEM(amplist, i, PyFloat_FromDouble(rms[i]));
    }

    return amplist;
}

static PyObject *
Server_setAutoStartChildren(Server *self, PyObject *arg)
{
    if (PyLong_Check(arg))
    {
        self->autoStartChildren = PyLong_AsLong(arg);
    }

    Py_RETURN_NONE;
}

static PyObject *
Server_getAutoStartChildren(Server *self)
{
    return PyLong_FromLong(self->autoStartChildren);
}

static PyObject *
Server_manualProcess(Server *self)
{
    if (self->rendering)
    {
        PyErr_SetString(PyExc_RuntimeError, "Recursive server processing from a callback is not supported.");
        return NULL;
    }

    Server_manual_process(self);

    Py_RETURN_NONE;
}

static PyMethodDef Server_methods[] =
{
    {"setAsioOptions", (PyCFunction)Server_setAsioOptions, METH_VARARGS | METH_KEYWORDS,
        "Set the native driver CLSID and ASIO hardware channel selectors before boot."},
    {"getAsioInfo", (PyCFunction)Server_getAsioInfo, METH_NOARGS, "Return native ASIO stream diagnostics."},
    {"asioControlPanel", (PyCFunction)Server_asioControlPanel, METH_NOARGS, "Show the inactive native driver's panel."},
    {"_setPortaudioHost", (PyCFunction)Server_setPortaudioHost, METH_O, "Require a PortAudio host type before boot."},
    {"setWasapiOptions", (PyCFunction)Server_setWasapiOptions, METH_VARARGS | METH_KEYWORDS,
        "Configure native WASAPI sharing mode, period in frames, and Unicode endpoint IDs before boot."},
    {"getWasapiInfo", (PyCFunction)Server_getWasapiInfo, METH_NOARGS,
        "Return negotiated WASAPI mode, device period, buffer size, wire format, and last HRESULT."},
    {"setInputDevice", (PyCFunction)Server_setInputDevice, METH_O, "Sets audio input device."},
    {"setOutputDevice", (PyCFunction)Server_setOutputDevice, METH_O, "Sets audio output device."},
    {"setInputOffset", (PyCFunction)Server_setInputOffset, METH_O, "Sets audio input channel offset."},
    {"setOutputOffset", (PyCFunction)Server_setOutputOffset, METH_O, "Sets audio output channel offset."},
    {"setInOutDevice", (PyCFunction)Server_setInOutDevice, METH_O, "Sets both audio input and output device."},
    {"setMidiInputDevice", (PyCFunction)Server_setMidiInputDevice, METH_O, "Sets MIDI input device."},
    {"setMidiOutputDevice", (PyCFunction)Server_setMidiOutputDevice, METH_O, "Sets MIDI output device."},
    {"deactivateMidi", (PyCFunction)Server_deactivateMidi, METH_NOARGS, "Deactivates midi callback."},
    {"setSamplingRate", (PyCFunction)Server_setSamplingRate, METH_O, "Sets the server's sampling rate."},
    {"setBufferSize", (PyCFunction)Server_setBufferSize, METH_O, "Sets the server's buffer size."},
    {"setGlobalDur", (PyCFunction)Server_setGlobalDur, METH_O, "Sets the server's globalDur attribute."},
    {"setGlobalDel", (PyCFunction)Server_setGlobalDel, METH_O, "Sets the server's globalDel attribute."},
    {"beginResamplingBlock", (PyCFunction)Server_beginResamplingBlock, METH_O, "Starts a resampling code block."},
    {"endResamplingBlock", (PyCFunction)Server_endResamplingBlock, METH_NOARGS, "Stops a resampling code block."},
    {"setNchnls", (PyCFunction)Server_setNchnls, METH_O, "Sets the server's number of output/input channels."},
    {"setIchnls", (PyCFunction)Server_setIchnls, METH_O, "Sets the server's number of input channels."},
    {"setDuplex", (PyCFunction)Server_setDuplex, METH_O, "Sets the server's duplex mode (0 = only out, 1 = in/out)."},
    {"setJackAuto", (PyCFunction)Server_setJackAuto, METH_VARARGS, "Tells the server to auto-connect Jack ports (0 = disable, 1 = enable)."},
    {"setJackAutoConnectInputPorts", (PyCFunction)Server_setJackAutoConnectInputPorts, METH_O, "Sets a list of ports to auto-connect inputs when using Jack."},
    {"setJackAutoConnectOutputPorts", (PyCFunction)Server_setJackAutoConnectOutputPorts, METH_O, "Sets a list of ports to auto-connect outputs when using Jack."},
    {"setJackAutoConnectMidiInputPort", (PyCFunction)Server_setJackAutoConnectMidiInputPort, METH_O, "Sets a list of ports to auto-connect midi inputs when using JackMidi."},
    {"setJackAutoConnectMidiOutputPort", (PyCFunction)Server_setJackAutoConnectMidiOutputPort, METH_O, "Sets a list of ports to auto-connect midi outputs when using JackMidi."},
    {"setJackInputPortNames", (PyCFunction)Server_setJackInputPortNames, METH_O, "Sets the short name of input ports for jack server."},
    {"setJackOutputPortNames", (PyCFunction)Server_setJackOutputPortNames, METH_O, "Sets the short name of output ports for jack server."},
    {"setJackMidiInputPortName", (PyCFunction)Server_setJackMidiInputPortName, METH_O, "Sets the short name of midi input port for jack server."},
    {"setJackMidiOutputPortName", (PyCFunction)Server_setJackMidiOutputPortName, METH_O, "Sets the short name of midi output port for jack server."},
    {"setIsJackTransportSlave", (PyCFunction)Server_setIsJackTransportSlave, METH_O, "Sets if the server's start/stop is slave of jack transport."},
    {"setGlobalSeed", (PyCFunction)Server_setGlobalSeed, METH_O, "Sets the server's global seed for random objects."},
    {"setAmp", (PyCFunction)Server_setAmp, METH_O, "Sets the overall amplitude."},
    {"setAmpCallable", (PyCFunction)Server_setAmpCallable, METH_O, "Sets the Server's GUI callable object."},
    {"setTimeCallable", (PyCFunction)Server_setTimeCallable, METH_O, "Sets the Server's TIME callable object."},
    {"setCallback", (PyCFunction)Server_setCallback, METH_O, "Sets the Server's CALLBACK callable object."},
    {"setVerbosity", (PyCFunction)Server_setVerbosity, METH_O, "Sets the verbosity."},
    {"allowMicrosoftMidiDevices", (PyCFunction)Server_allowMicrosoftMidiDevices, METH_NOARGS, "Allow Microsoft Midi Mapper or GS Wavetable Synth devices."},
    {"setStartOffset", (PyCFunction)Server_setStartOffset, METH_O, "Sets starting time offset."},
    {"boot", (PyCFunction)Server_boot, METH_O, "Setup and boot the server."},
    {"shutdown", (PyCFunction)Server_shutdown, METH_NOARGS, "Shut down the server."},
    {"start", (PyCFunction)Server_start, METH_NOARGS, "Starts the server's callback loop."},
    {"stop", (PyCFunction)Server_stop, METH_NOARGS, "Stops the server's callback loop."},
    {"recordOptions", (PyCFunction)Server_recordOptions, METH_VARARGS | METH_KEYWORDS, "Sets format settings for offline rendering and global recording."},
    {"recstart", (PyCFunction)Server_start_rec, METH_VARARGS | METH_KEYWORDS, "Start automatic output recording."},
    {"recstop", (PyCFunction)Server_stop_rec, METH_NOARGS, "Stop automatic output recording."},
    {"addStream", (PyCFunction)Server_addStream, METH_VARARGS, "Adds an audio stream to the server."},
    {"removeStream", (PyCFunction)Server_removeStream, METH_VARARGS, "Removes an audio stream from the server."},
    {"changeStreamPosition", (PyCFunction)Server_changeStreamPosition, METH_VARARGS, "Puts an audio stream before another one in the stack."},
    {"noteout", (PyCFunction)Server_noteout, METH_VARARGS, "Send a Midi note event to Portmidi output stream."},
    {"afterout", (PyCFunction)Server_afterout, METH_VARARGS, "Send an aftertouch event to Portmidi output stream."},
    {"ctlout", (PyCFunction)Server_ctlout, METH_VARARGS, "Send a control change event to Portmidi output stream."},
    {"programout", (PyCFunction)Server_programout, METH_VARARGS, "Send a program change event to Portmidi output stream."},
    {"pressout", (PyCFunction)Server_pressout, METH_VARARGS, "Send a channel pressure event to Portmidi output stream."},
    {"bendout", (PyCFunction)Server_bendout, METH_VARARGS, "Send a pitch bend event to Portmidi output stream."},
    {"sysexout", (PyCFunction)Server_sysexout, METH_VARARGS, "Send a system exclusive message to midi output stream."},
    {"makenote", (PyCFunction)Server_makenote, METH_VARARGS, "Send a Midi noteon event followed by its corresponding noteoff event."},
    {"addMidiEvent", (PyCFunction)Server_addMidiEvent, METH_VARARGS, "Add a midi event manually (without using portmidi callback)."},
    {"getStreams", (PyCFunction)Server_getStreams, METH_NOARGS, "Returns the list of streams added to the server."},
    {"getSamplingRate", (PyCFunction)Server_getSamplingRate, METH_NOARGS, "Returns the server's sampling rate."},
    {"getNchnls", (PyCFunction)Server_getNchnls, METH_NOARGS, "Returns the server's current number of output channels."},
    {"getIchnls", (PyCFunction)Server_getIchnls, METH_NOARGS, "Returns the server's current number of input channels."},
    {"getGlobalSeed", (PyCFunction)Server_getGlobalSeed, METH_NOARGS, "Returns the server's global seed."},
    {"getBufferSize", (PyCFunction)Server_getBufferSize, METH_NOARGS, "Returns the server's buffer size."},
    {"getGlobalDur", (PyCFunction)Server_getGlobalDur, METH_NOARGS, "Returns the server's globalDur attribute."},
    {"getGlobalDel", (PyCFunction)Server_getGlobalDel, METH_NOARGS, "Returns the server's globalDel attribute."},
    {"getIsBooted", (PyCFunction)Server_getIsBooted, METH_NOARGS, "Returns 1 if the server is booted, otherwise returns 0."},
    {"getIsStarted", (PyCFunction)Server_getIsStarted, METH_NOARGS, "Returns 1 if the server is started, otherwise returns 0."},
    {"getMidiActive", (PyCFunction)Server_getMidiActive, METH_NOARGS, "Returns 1 if midi callback is active, otherwise returns 0."},
    {"_setDefaultRecPath", (PyCFunction)Server_setDefaultRecPath, METH_VARARGS | METH_KEYWORDS, "Sets the default recording path."},
    {"setServer", (PyCFunction)Server_setServer, METH_NOARGS, "Sets this server as the one to use for new objects when using the embedded device"},
    {"getInputAddr", (PyCFunction)Server_getInputAddr, METH_NOARGS, "Get the embedded device input buffer memory address"},
    {"getOutputAddr", (PyCFunction)Server_getOutputAddr, METH_NOARGS, "Get the embedded device output buffer memory address"},
    {"getServerID", (PyCFunction)Server_getServerID, METH_NOARGS, "Get the embedded device server memory address"},
    {"getServerAddr", (PyCFunction)Server_getServerAddr, METH_NOARGS, "Get the embedded device server memory address"},
    {"getEmbedICallbackAddr", (PyCFunction)Server_getEmbedICallbackAddr, METH_NOARGS, "Get the embedded device interleaved callback method memory address"},
    {"getCurrentTime", (PyCFunction)Server_getCurrentTime, METH_NOARGS, "Get the current time as a formatted string."},
    {"getCurrentTimeInSamples", (PyCFunction)Server_getCurrentTimeInSamples, METH_NOARGS, "Get the current time as a number of elapsed samples."},
    {"getCurrentAmp", (PyCFunction)Server_getCurrentAmp, METH_NOARGS, "Get the current global amplitudes as a list of floats."},
    {"setAutoStartChildren", (PyCFunction)Server_setAutoStartChildren, METH_O, "Sets autoStartChildren attribute."},
    {"getAutoStartChildren", (PyCFunction)Server_getAutoStartChildren, METH_NOARGS, "Gets autoStartChildren attribute."},
    {"process", (PyCFunction)Server_manualProcess, METH_NOARGS, "Compute one buffer size of samples in manual mode."},
    {NULL}  /* Sentinel */
};

static PyMemberDef Server_members[] =
{
    {"streams", T_OBJECT_EX, offsetof(Server, streams), 0, "Server's streams list."},
    {NULL}  /* Sentinel */
};

static PyType_Slot ServerType_slots[] =
{
    {Py_tp_dealloc, Server_dealloc},
    {Py_tp_doc, "Pyo Server object. Handles communication with Portaudio and processing callback loop."},
    {Py_tp_traverse, Server_traverse},
    {Py_tp_clear, Server_clear},
    {Py_tp_methods, Server_methods},
    {Py_tp_members, Server_members},
    {Py_tp_init, Server_init},
    {Py_tp_new, Server_new},
    {0, NULL}
};

static PyType_Spec ServerType_spec =
{
    "_pyo.Server",
    sizeof(Server),
    0,
    Py_TPFLAGS_DEFAULT,
    ServerType_slots
};

PyTypeObject *
PyoCreateServerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ServerType_spec, NULL);
}
