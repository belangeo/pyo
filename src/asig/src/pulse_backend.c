/*
 * SPDX-License-Identifier: ISC
 *
 * Copyright (c) 2026 Olivier Belanger
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include "pulse_backend.h"

#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <pulse/pulseaudio.h>

/* Number of capture blocks retained before discarding oldest input. */
#define ASIG_PULSE_CAPTURE_BLOCKS 8

/* PulseAudio objects and audio buffers, protected by the threaded-mainloop lock. */
struct asig_pulse_state
{
    asig_server *server;
    asig_pulse_hooks hooks;
    pa_threaded_mainloop *mainloop;
    pa_context *connection;
    pa_stream *playback;
    pa_stream *capture;
    pa_defer_event *kick;
    atomic_int failed;
    int thread_started;
    int closing;
    int active;
    int frames;
    double sample_rate;
    int channels;
    int input_channels;
    int input_offset;
    int output_offset;
    float *output;
    float *wire_output;
    asig_sample *input;
    float *capture_ring;
    size_t capture_capacity;
    size_t capture_head;
    size_t capture_count;
    size_t output_bytes;
    size_t output_position;
};

static void asig_pulse_fail(asig_pulse *self)
{
    asig_pulse_state *state = self->state;
    if (!state->closing && !atomic_exchange(&state->failed, 1) && state->hooks.unavailable)
    {
        state->hooks.unavailable(state->hooks.context);
    }

    pa_threaded_mainloop_signal(state->mainloop, 0);
}

static void asig_pulse_context_changed(pa_context *connection, void *object)
{
    asig_pulse *self = object;
    pa_context_state_t status = pa_context_get_state(connection);
    if (status == PA_CONTEXT_FAILED || status == PA_CONTEXT_TERMINATED)
    {
        asig_pulse_fail(self);
    }

    pa_threaded_mainloop_signal(self->state->mainloop, 0);
}

static void asig_pulse_stream_changed(pa_stream *stream, void *object)
{
    asig_pulse *self = object;
    pa_stream_state_t status = pa_stream_get_state(stream);
    if (status == PA_STREAM_FAILED || status == PA_STREAM_TERMINATED)
    {
        asig_pulse_fail(self);
    }

    pa_threaded_mainloop_signal(self->state->mainloop, 0);
}

static void asig_pulse_capture_ready(pa_stream *stream, size_t bytes, void *object)
{
    asig_pulse *self = object;
    asig_pulse_state *state = self->state;
    (void)bytes;
    while (pa_stream_readable_size(stream) > 0 && asig_pulse_is_usable(self))
    {
        const void *data;
        size_t size;
        size_t index;
        if (pa_stream_peek(stream, &data, &size) < 0)
        {
            asig_pulse_fail(self);
            break;
        }

        if (size == 0)
        {
            break;
        }

        if (state->active)
        {
            const float *samples = data;
            for (index = 0; index < size / sizeof(float); index++)
            {
                size_t tail;
                if (state->capture_count == state->capture_capacity)
                {
                    state->capture_head = (state->capture_head + 1) % state->capture_capacity;
                    state->capture_count--;
                }

                tail = (state->capture_head + state->capture_count) % state->capture_capacity;
                state->capture_ring[tail] = samples ? samples[index] : 0;
                state->capture_count++;
            }
        }

        if (pa_stream_drop(stream) < 0)
        {
            asig_pulse_fail(self);
            break;
        }
    }
}

static void asig_pulse_render(asig_pulse *self)
{
    asig_pulse_state *state = self->state;
    int frame;
    int channel;
    int capture_channels = state->input_channels + state->input_offset;
    int playback_channels = state->channels + state->output_offset;
    if (state->input_channels)
    {
        for (frame = 0; frame < state->frames; frame++)
        {
            for (channel = 0; channel < capture_channels; channel++)
            {
                float sample = 0;
                if (state->capture_count)
                {
                    sample = state->capture_ring[state->capture_head];
                    state->capture_head = (state->capture_head + 1) % state->capture_capacity;
                    state->capture_count--;
                }

                if (channel >= state->input_offset)
                {
                    size_t index = (size_t)frame * state->input_channels + channel - state->input_offset;
                    state->input[index] = (asig_sample)sample;
                }
            }
        }
    }

    if (state->hooks.render)
    {
        state->hooks.render(state->hooks.context, state->input, state->output);
    }
    else
    {
        asig_server_process(state->server, state->output, NULL, NULL);
    }

    for (frame = 0; frame < state->frames; frame++)
    {
        for (channel = 0; channel < playback_channels; channel++)
        {
            state->wire_output[(size_t)frame * playback_channels + channel] = channel < state->output_offset ? 0 :
                state->output[(size_t)frame * state->channels + channel - state->output_offset];
        }
    }

    state->output_position = 0;
}

static void asig_pulse_playback_ready(pa_stream *stream, size_t bytes, void *object)
{
    asig_pulse *self = object;
    asig_pulse_state *state = self->state;
    size_t frame_bytes = (size_t)(state->channels + state->output_offset) * sizeof(float);
    bytes -= bytes % frame_bytes;
    while (bytes && state->active && asig_pulse_is_usable(self))
    {
        size_t count;
        if (state->output_position == state->output_bytes)
        {
            asig_pulse_render(self);
        }

        if (!state->active || !asig_pulse_is_usable(self))
        {
            break;
        }

        count = state->output_bytes - state->output_position;
        if (count > bytes)
        {
            count = bytes;
        }

        const unsigned char *data = (const unsigned char *)state->wire_output + state->output_position;
        if (pa_stream_write(stream, data, count, NULL, 0, PA_SEEK_RELATIVE) < 0)
        {
            asig_pulse_fail(self);
            break;
        }

        state->output_position += count;
        bytes -= count;
    }
}

static void asig_pulse_kick(pa_mainloop_api *api, pa_defer_event *event, void *object)
{
    asig_pulse *self = object;
    asig_pulse_state *state = self->state;
    api->defer_enable(event, 0);
    if (state->active && asig_pulse_is_usable(self))
    {
        size_t writable = pa_stream_writable_size(state->playback);
        if (writable == (size_t)-1)
        {
            asig_pulse_fail(self);
        }
        else
        {
            asig_pulse_playback_ready(state->playback, writable, self);
        }
    }
}

static void asig_pulse_operation_done(pa_stream *stream, int success, void *object)
{
    asig_pulse *self = object;
    (void)stream;
    if (!success)
    {
        asig_pulse_fail(self);
    }

    pa_threaded_mainloop_signal(self->state->mainloop, 0);
}

static int asig_pulse_wait_operation(asig_pulse *self, pa_operation *operation)
{
    if (!operation)
    {
        asig_pulse_fail(self);

        return 0;
    }

    while (pa_operation_get_state(operation) == PA_OPERATION_RUNNING && asig_pulse_is_usable(self))
    {
        pa_threaded_mainloop_wait(self->state->mainloop);
    }

    int success = pa_operation_get_state(operation) == PA_OPERATION_DONE && asig_pulse_is_usable(self);
    pa_operation_cancel(operation);
    pa_operation_unref(operation);

    return success;
}

int asig_pulse_is_usable(const asig_pulse *self)
{
    return self && self->state && !atomic_load(&self->state->failed);
}

asig_status asig_pulse_activate(asig_pulse *self)
{
    asig_pulse_state *state;
    int success = 1;
    if (!self || !self->state || pa_threaded_mainloop_in_thread(self->state->mainloop))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    state = self->state;
    if (state->server->buffer_size != state->frames || state->server->nchnls != state->channels ||
        state->server->sampling_rate != state->sample_rate)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    pa_threaded_mainloop_lock(state->mainloop);
    if (!asig_pulse_is_usable(self))
    {
        pa_threaded_mainloop_unlock(state->mainloop);

        return ASIG_IO_ERROR;
    }

    if (!state->active)
    {
        state->capture_head = state->capture_count = 0;
        state->output_position = state->output_bytes;
        state->active = 1;
        if (state->capture)
        {
            success = asig_pulse_wait_operation(
                self,
                pa_stream_cork(state->capture, 0, asig_pulse_operation_done, self)
            );
        }

        if (success)
        {
            success = asig_pulse_wait_operation(
                self,
                pa_stream_cork(state->playback, 0, asig_pulse_operation_done, self)
            );
        }

        if (success)
        {
            pa_mainloop_api *api = pa_threaded_mainloop_get_api(state->mainloop);
            api->defer_enable(state->kick, 1);
        }

        if (!success)
        {
            state->active = 0;
        }
    }

    pa_threaded_mainloop_unlock(state->mainloop);

    return success ? ASIG_OK : ASIG_IO_ERROR;
}

asig_status asig_pulse_deactivate(asig_pulse *self)
{
    asig_pulse_state *state;
    int in_thread;
    int success = 1;
    if (!self || !self->state)
    {
        return ASIG_OK;
    }

    state = self->state;
    in_thread = pa_threaded_mainloop_in_thread(state->mainloop);
    if (!in_thread)
    {
        pa_threaded_mainloop_lock(state->mainloop);
    }

    if (state->active)
    {
        state->active = 0;
        pa_stream *streams[2] = {state->playback, state->capture};
        for (int index = 0; index < 2 && asig_pulse_is_usable(self); index++)
        {
            if (!streams[index])
            {
                continue;
            }

            pa_operation *operation = pa_stream_cork(streams[index], 1, asig_pulse_operation_done, self);
            if (in_thread)
            {
                if (operation)
                {
                    pa_operation_unref(operation);
                }
            }
            else if (!asig_pulse_wait_operation(self, operation))
            {
                success = 0;
            }
        }

        if (!in_thread && asig_pulse_is_usable(self))
        {
            success &= asig_pulse_wait_operation(
                self,
                pa_stream_flush(state->playback, asig_pulse_operation_done, self)
            );
        }
    }

    if (!in_thread)
    {
        pa_threaded_mainloop_unlock(state->mainloop);
    }

    return success ? ASIG_OK : ASIG_IO_ERROR;
}

asig_status asig_pulse_close(asig_pulse *self)
{
    asig_pulse_state *state;
    if (!self || !self->state)
    {
        return ASIG_OK;
    }

    state = self->state;
    if (state->mainloop && pa_threaded_mainloop_in_thread(state->mainloop))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (state->thread_started)
    {
        pa_threaded_mainloop_lock(state->mainloop);
    }

    state->closing = 1;
    if (state->kick)
    {
        pa_mainloop_api *api = pa_threaded_mainloop_get_api(state->mainloop);
        api->defer_free(state->kick);
    }

    if (state->playback)
    {
        pa_stream_disconnect(state->playback);
        pa_stream_unref(state->playback);
    }

    if (state->capture)
    {
        pa_stream_disconnect(state->capture);
        pa_stream_unref(state->capture);
    }

    if (state->connection)
    {
        pa_context_disconnect(state->connection);
        pa_context_unref(state->connection);
    }

    if (state->thread_started)
    {
        pa_threaded_mainloop_unlock(state->mainloop);
        pa_threaded_mainloop_stop(state->mainloop);
    }

    if (state->mainloop)
    {
        pa_threaded_mainloop_free(state->mainloop);
    }

    free(state->input);
    free(state->output);
    free(state->wire_output);
    free(state->capture_ring);
    free(state);
    self->state = NULL;

    return ASIG_OK;
}

asig_status asig_pulse_open(asig_pulse *self, asig_server *server, const asig_pulse_config *config)
{
    asig_pulse_state *state;
    asig_status result = ASIG_OUT_OF_MEMORY;
    pa_sample_spec playback_spec;
    pa_sample_spec capture_spec;
    pa_buffer_attr playback_attr = {UINT32_MAX, UINT32_MAX, 0, UINT32_MAX, UINT32_MAX};
    pa_buffer_attr capture_attr = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
    int locked = 0;
    if (!self || self->state || !server || !server->mix_buffer || !config ||
        !config->client_name || !config->client_name[0] || !isfinite(server->sampling_rate) ||
        server->sampling_rate <= 0 || server->sampling_rate > PA_RATE_MAX ||
        floor(server->sampling_rate) != server->sampling_rate || server->buffer_size <= 0 ||
        server->nchnls <= 0 || config->input_channels < 0 || config->input_offset < 0 ||
        config->output_offset < 0 || server->nchnls > (int)PA_CHANNELS_MAX ||
        config->output_offset > (int)PA_CHANNELS_MAX - server->nchnls ||
        config->input_channels > (int)PA_CHANNELS_MAX ||
        config->input_offset > (int)PA_CHANNELS_MAX - config->input_channels)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    playback_spec.format = PA_SAMPLE_FLOAT32NE;
    playback_spec.rate = (uint32_t)server->sampling_rate;
    playback_spec.channels = (uint8_t)(server->nchnls + config->output_offset);
    capture_spec = playback_spec;
    capture_spec.channels = (uint8_t)(config->input_channels + config->input_offset);
    size_t playback_frame_bytes = pa_frame_size(&playback_spec);
    size_t capture_frame_bytes = config->input_channels ? pa_frame_size(&capture_spec) : 0;
    if ((size_t)server->buffer_size > UINT32_MAX / playback_frame_bytes / 2 ||
        (capture_frame_bytes && ((size_t)server->buffer_size > UINT32_MAX / capture_frame_bytes ||
         (size_t)server->buffer_size > SIZE_MAX / capture_frame_bytes / ASIG_PULSE_CAPTURE_BLOCKS)) ||
        (size_t)server->buffer_size > SIZE_MAX / (config->input_channels + 1) / sizeof(asig_sample))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t playback_bytes = (size_t)server->buffer_size * playback_frame_bytes;
    size_t capture_bytes = (size_t)server->buffer_size * capture_frame_bytes;

    state = calloc(1, sizeof(*state));
    if (!state)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    self->state = state;
    atomic_init(&state->failed, 0);
    state->server = server;
    state->hooks = config->hooks;
    state->frames = server->buffer_size;
    state->sample_rate = server->sampling_rate;
    state->channels = server->nchnls;
    state->input_channels = config->input_channels;
    state->input_offset = config->input_offset;
    state->output_offset = config->output_offset;
    state->output_bytes = playback_bytes;
    state->output_position = playback_bytes;
    state->output = calloc((size_t)state->frames * state->channels, sizeof(float));
    state->wire_output = calloc(1, playback_bytes);
    if (state->input_channels)
    {
        state->input = calloc((size_t)state->frames * state->input_channels, sizeof(asig_sample));
        state->capture_capacity = capture_bytes / sizeof(float) * ASIG_PULSE_CAPTURE_BLOCKS;
        state->capture_ring = calloc(state->capture_capacity, sizeof(float));
    }

    state->mainloop = pa_threaded_mainloop_new();
    if (!state->output || !state->wire_output || !state->mainloop ||
        (state->input_channels && (!state->input || !state->capture_ring)))
    {
        goto fail;
    }

    state->connection = pa_context_new(pa_threaded_mainloop_get_api(state->mainloop), config->client_name);
    if (!state->connection)
    {
        goto fail;
    }

    pa_mainloop_api *api = pa_threaded_mainloop_get_api(state->mainloop);
    state->kick = api->defer_new(api, asig_pulse_kick, self);
    if (!state->kick)
    {
        goto fail;
    }

    api->defer_enable(state->kick, 0);
    result = ASIG_IO_ERROR;
    pa_context_set_state_callback(state->connection, asig_pulse_context_changed, self);
    if (pa_threaded_mainloop_start(state->mainloop) < 0)
    {
        goto fail;
    }

    state->thread_started = 1;
    pa_threaded_mainloop_lock(state->mainloop);
    locked = 1;
    if (pa_context_connect(state->connection, config->server_name, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0)
    {
        goto fail;
    }

    while (pa_context_get_state(state->connection) != PA_CONTEXT_READY && asig_pulse_is_usable(self))
    {
        pa_threaded_mainloop_wait(state->mainloop);
    }

    if (!asig_pulse_is_usable(self))
    {
        goto fail;
    }

    state->playback = pa_stream_new(state->connection, "asig playback", &playback_spec, NULL);
    if (!state->playback)
    {
        goto fail;
    }

    playback_attr.tlength = (uint32_t)playback_bytes * 2;
    playback_attr.minreq = (uint32_t)playback_bytes;
    pa_stream_set_state_callback(state->playback, asig_pulse_stream_changed, self);
    pa_stream_set_write_callback(state->playback, asig_pulse_playback_ready, self);
    if (pa_stream_connect_playback(
        state->playback,
        config->sink_name,
        &playback_attr,
        PA_STREAM_START_CORKED | PA_STREAM_ADJUST_LATENCY,
        NULL,
        NULL
    ) < 0)
    {
        goto fail;
    }

    if (state->input_channels)
    {
        state->capture = pa_stream_new(state->connection, "asig capture", &capture_spec, NULL);
        if (!state->capture)
        {
            goto fail;
        }

        capture_attr.fragsize = (uint32_t)capture_bytes;
        pa_stream_set_state_callback(state->capture, asig_pulse_stream_changed, self);
        pa_stream_set_read_callback(state->capture, asig_pulse_capture_ready, self);
        if (pa_stream_connect_record(
            state->capture,
            config->source_name,
            &capture_attr,
            PA_STREAM_START_CORKED | PA_STREAM_ADJUST_LATENCY
        ) < 0)
        {
            goto fail;
        }
    }

    while (asig_pulse_is_usable(self) && (pa_stream_get_state(state->playback) != PA_STREAM_READY ||
           (state->capture && pa_stream_get_state(state->capture) != PA_STREAM_READY)))
    {
        pa_threaded_mainloop_wait(state->mainloop);
    }

    if (!asig_pulse_is_usable(self))
    {
        goto fail;
    }

    pa_threaded_mainloop_unlock(state->mainloop);

    return ASIG_OK;

fail:
    if (locked)
    {
        pa_threaded_mainloop_unlock(state->mainloop);
    }

    asig_pulse_close(self);

    return result;
}
