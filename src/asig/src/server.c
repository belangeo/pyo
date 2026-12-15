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

#include "server.h"

#include <limits.h>
#include <math.h>
#include <string.h>

int asig_sample_rate_is_valid(double sample_rate)
{
    return isfinite(sample_rate) && sample_rate > 0;
}

asig_status asig_server_init(asig_server *server, const asig_allocator *allocator)
{
    asig_allocator selected;

    if (!server)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Preserve an allocator descriptor stored inside server before clearing it. */
    selected = allocator ? *allocator : asig_default_allocator();
    memset(server, 0, sizeof(*server));

    if (!asig_allocator_is_valid(&selected))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    server->allocator = selected;
    server->amp = 1;
    server->next_stream_id = 1;
    server->current_resampling = server->last_resampling = 1;

    return ASIG_OK;
}

static int valid_resampling(double rate, int frames, int factor)
{
    unsigned int magnitude;

    if (factor == 0 || factor == INT_MIN)
        return 0;

    magnitude = (unsigned int)(factor < 0 ? -factor : factor);
    if (magnitude & (magnitude - 1))
        return 0;

    if (factor < 0)
        return frames / (int)magnitude > 0 && rate / magnitude > 0;

    return frames > 0 && frames <= INT_MAX / factor &&
        asig_sample_rate_is_valid(rate * factor);
}

asig_status asig_server_begin_resampling(asig_server *server, int factor)
{
    if (!server || !valid_resampling(server->sampling_rate, server->buffer_size, factor))
        return ASIG_INVALID_ARGUMENT;

    server->last_resampling = server->current_resampling;
    server->current_resampling = factor;

    return ASIG_OK;
}

void asig_server_end_resampling(asig_server *server)
{
    server->last_resampling = server->current_resampling;
    server->current_resampling = 1;
}

int asig_server_get_resampling(const asig_server *server)
{
    return server->current_resampling;
}

int asig_server_get_last_resampling(const asig_server *server)
{
    return server->last_resampling;
}

double asig_server_get_sample_rate(const asig_server *server)
{
    if (server->current_resampling < 0)
        return server->sampling_rate / -server->current_resampling;

    return server->sampling_rate * server->current_resampling;
}

int asig_server_get_buffer_size(const asig_server *server)
{
    if (server->current_resampling < 0)
        return server->buffer_size / -server->current_resampling;

    return server->buffer_size * server->current_resampling;
}

asig_status asig_server_configure(asig_server *server, double sample_rate, int frames, int channels)
{
    size_t samples;
    asig_sample *buffer;

    if (!server || !server->allocator.alloc || !asig_sample_rate_is_valid(sample_rate) ||
        sample_rate > INT_MAX || frames <= 0 || channels <= 0 || server->stream_count ||
        !valid_resampling(sample_rate, frames, server->current_resampling) ||
        (size_t)channels > SIZE_MAX / (size_t)frames / sizeof(*buffer))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    samples = (size_t)frames * (size_t)channels;
    buffer = server->mix_buffer
        ? server->allocator.realloc(server->allocator.context, server->mix_buffer, samples * sizeof(*buffer))
        : server->allocator.alloc(server->allocator.context, samples * sizeof(*buffer));

    if (!buffer)
        return ASIG_OUT_OF_MEMORY;

    server->mix_buffer = buffer;
    server->sampling_rate = sample_rate;
    server->buffer_size = frames;
    server->nchnls = channels;
    server->time_step = (int)(.005 * sample_rate);
    if (server->time_step < 1)
        server->time_step = 1;

    return ASIG_OK;
}

void asig_server_clear(asig_server *server)
{
    int i;
    for (i = 0; i < server->stream_count; ++i)
        server->streams[i]->server = NULL;
    server->stream_count = 0;
}

void asig_server_destroy(asig_server *server)
{
    if (!server)
        return;

    asig_server_clear(server);

    if (server->streams)
        server->allocator.free(server->allocator.context, server->streams);

    if (server->mix_buffer)
        server->allocator.free(server->allocator.context, server->mix_buffer);

    memset(server, 0, sizeof(*server));
}

asig_status asig_server_reserve(asig_server *server, size_t capacity)
{
    asig_stream **streams;

    if (!server || !server->allocator.alloc || capacity > INT_MAX ||
        capacity > SIZE_MAX / sizeof(*streams))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (capacity <= server->capacity)
        return ASIG_OK;

    streams = server->streams
        ? server->allocator.realloc(server->allocator.context, server->streams, capacity * sizeof(*streams))
        : server->allocator.alloc(server->allocator.context, capacity * sizeof(*streams));

    if (!streams)
        return ASIG_OUT_OF_MEMORY;

    server->streams = streams;
    server->capacity = capacity;

    return ASIG_OK;
}

int asig_server_new_stream_id(asig_server *server)
{
    if (server->next_stream_id == INT_MAX)
        return -1;

    return server->next_stream_id++;
}

asig_status asig_server_add(asig_server *server, asig_stream *stream)
{
    int i;
    asig_status status;

    if (!server || !stream || !server->allocator.alloc || server->stream_count == INT_MAX ||
        (stream->server && stream->server != server))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (i = 0; i < server->stream_count; ++i)
    {
        if (server->streams[i] == stream)
            return ASIG_INVALID_ARGUMENT;
    }

    if ((size_t)server->stream_count == server->capacity)
    {
        size_t capacity = server->capacity ? server->capacity * 2 : 16;
        if (capacity > INT_MAX)
            capacity = INT_MAX;
        status = asig_server_reserve(server, capacity);
        if (status != ASIG_OK)
            return status;
    }

    if (stream->sid == 0)
    {
        int id = asig_server_new_stream_id(server);
        if (id < 0)
            return ASIG_INVALID_ARGUMENT;
        stream->sid = id;
    }

    stream->server = server;
    server->streams[server->stream_count++] = stream;

    return ASIG_OK;
}

int asig_server_remove(asig_server *server, asig_stream *stream)
{
    int i;
    for (i = 0; i < server->stream_count; ++i)
    {
        if (server->streams[i] == stream)
        {
            stream->server = NULL;
            --server->stream_count;
            memmove(
                server->streams + i,
                server->streams + i + 1,
                (size_t)(server->stream_count - i) * sizeof(*server->streams)
            );
            return 1;
        }
    }

    return 0;
}

asig_status asig_server_move_before(asig_server *server, asig_stream *stream, asig_stream *reference)
{
    int from = -1, to = -1, i;
    for (i = 0; i < server->stream_count; ++i)
    {
        if (server->streams[i] == stream)
            from = i;
        if (server->streams[i] == reference)
            to = i;
    }

    if (from < 0 || to < 0)
        return ASIG_INVALID_ARGUMENT;

    if (from == to)
    {
        /* The legacy list removes the entry before searching for its own ID;
         * that search misses, so self-reference appends the entry at the end. */
        memmove(server->streams + from, server->streams + from + 1,
            (size_t)(server->stream_count - from - 1) * sizeof(*server->streams));
        server->streams[server->stream_count - 1] = stream;
        return ASIG_OK;
    }

    asig_server_remove(server, stream);

    if (from < to)
        --to;

    memmove(server->streams + to + 1, server->streams + to,
        (size_t)(server->stream_count - to) * sizeof(*server->streams));

    server->streams[to] = stream;
    stream->server = server;
    ++server->stream_count;

    return ASIG_OK;
}

void asig_server_process(asig_server *server, float *out, const asig_server_hooks *hooks, void *context)
{
    int i, j, chnl;
    asig_sample amp = server->amp;

    memset(server->mix_buffer, 0,
        (size_t)server->nchnls * (size_t)server->buffer_size * sizeof(*server->mix_buffer));

    if (hooks && hooks->before_block)
        hooks->before_block(context);

    for (i = 0; i < server->stream_count; ++i)
    {
        asig_stream *stream = server->streams[i];
        if (stream->active == 1)
        {
            void (*release)(void *) = stream->release;
            void *stream_object = stream->object;
            if (stream->retain)
                stream->retain(stream_object);
            if (stream->process)
                stream->process(stream_object);
            chnl = stream->chnl;
            if (stream->todac && chnl >= 0 && chnl < server->nchnls &&
                stream->data && stream->bufsize >= server->buffer_size)
            {
                asig_sample *buffer = server->mix_buffer + (size_t)chnl * server->buffer_size;
                for (j = 0; j < server->buffer_size; ++j)
                    buffer[j] += stream->data[j];
            }

            if (stream->duration)
                asig_stream_increment_duration(stream);

            if (release)
                release(stream_object);
        }
        else if (stream->buffer_count_wait)
            asig_stream_increment_wait(stream);
    }

    if (hooks && hooks->after_streams)
        hooks->after_streams(context);

    server->elapsed_samples += (unsigned long)server->buffer_size;

    if (hooks && hooks->before_output)
        hooks->before_output(context);

    if (amp != server->last_amp)
    {
        server->time_count = 0;
        server->step_val = (amp - server->current_amp) / server->time_step;
        server->last_amp = amp;
    }

    for (i = 0; i < server->buffer_size; ++i)
    {
        if (server->time_count < server->time_step)
        {
            server->current_amp += server->step_val;
            ++server->time_count;
        }

        for (j = 0; j < server->nchnls; ++j)
        {
            out[(size_t)i * server->nchnls + j] =
                (float)((float)server->mix_buffer[(size_t)j * server->buffer_size + i] * server->current_amp);
        }
    }
}

void asig_server_peak_squared(const float *output, int frames, int channels, float *levels)
{
    int i, j;
    for (j = 0; j < channels; ++j)
    {
        levels[j] = 0;
        for (i = 0; i < frames; ++i)
        {
            float value = output[(size_t)i * channels + j];
            value *= value;
            if (value > levels[j])
                levels[j] = value;
        }
    }
}

void asig_server_smooth_meter(const float *levels, float *previous, int channels)
{
    int j;
    for (j = 0; j < channels; ++j)
    {
        previous[j] = (float)((levels[j] + previous[j]) * .5);
    }
}
