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

#include "seqer.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Commit prepared pointer storage without allocating or freeing in the audio callback. */
static void seqer_commit_sequence(asig_seqer *self)
{
    double *previous = self->seq;
    self->seq = self->pending_seq;
    self->pending_seq = previous;
    self->seqsize = self->pending_size;
    self->newseq = 0;
}

static void seqer_generate_ii(asig_seqer *self)
{
    double tm, sp;
    int i;

    tm = self->time;
    sp = self->speed;

    for (i = 0; i < (self->poly * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = 0.0;
    }

    if (self->to_stop)
    {
        asig_stream_stop(&self->base.stream);
        self->to_stop = 0;
        return;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (!isfinite(tm) || tm <= 0 || !isfinite(sp))
        {
            continue;
        }

        self->current_time += (self->sample_to_sec * sp);

        if (self->current_time >= self->when)
        {
            self->current_time -= self->when;
            self->when = self->seq[self->tap] * tm;
            self->buffer_streams[i + self->voice_count * self->base.bufsize] = 1.0;
            self->voice_count++;

            if (self->voice_count >= self->poly)
            {
                self->voice_count = 0;
            }

            self->tap++;

            if (self->tap >= self->seqsize)
            {
                self->tap = 0;

                if (self->newseq == 1)
                {
                    seqer_commit_sequence(self);
                }

                if (self->onlyonce)
                {
                    self->to_stop = 1;
                    return;
                }
            }
        }
    }
}

static void seqer_generate_ai(asig_seqer *self)
{
    int i;
    double sp;

    const asig_sample *time = self->time_stream->data;
    sp = self->speed;

    for (i = 0; i < (self->poly * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = 0.0;
    }

    if (self->to_stop)
    {
        asig_stream_stop(&self->base.stream);
        self->to_stop = 0;
        return;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (!isfinite(time[i]) || time[i] <= 0 || !isfinite(sp))
        {
            continue;
        }

        self->current_time += (self->sample_to_sec * sp);

        if (self->current_time >= self->when)
        {
            self->current_time -= self->when;
            self->when = self->seq[self->tap] * (double)time[i];
            self->buffer_streams[i + self->voice_count * self->base.bufsize] = 1.0;
            self->voice_count++;

            if (self->voice_count >= self->poly)
            {
                self->voice_count = 0;
            }

            self->tap++;

            if (self->tap >= self->seqsize)
            {
                self->tap = 0;

                if (self->newseq == 1)
                {
                    seqer_commit_sequence(self);
                }

                if (self->onlyonce)
                {
                    self->to_stop = 1;
                    return;
                }
            }
        }
    }
}

static void seqer_generate_ia(asig_seqer *self)
{
    double tm;
    int i;

    tm = self->time;
    const asig_sample *speed = self->speed_stream->data;

    for (i = 0; i < (self->poly * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = 0.0;
    }

    if (self->to_stop)
    {
        asig_stream_stop(&self->base.stream);
        self->to_stop = 0;
        return;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (!isfinite(tm) || tm <= 0 || !isfinite(speed[i]))
        {
            continue;
        }

        self->current_time += (self->sample_to_sec * (double)speed[i]);

        if (self->current_time >= self->when)
        {
            self->current_time -= self->when;
            self->when = self->seq[self->tap] * tm;
            self->buffer_streams[i + self->voice_count * self->base.bufsize] = 1.0;
            self->voice_count++;

            if (self->voice_count >= self->poly)
            {
                self->voice_count = 0;
            }

            self->tap++;

            if (self->tap >= self->seqsize)
            {
                self->tap = 0;

                if (self->newseq == 1)
                {
                    seqer_commit_sequence(self);
                }

                if (self->onlyonce)
                {
                    self->to_stop = 1;
                    return;
                }
            }
        }
    }
}

static void seqer_generate_aa(asig_seqer *self)
{
    int i;

    const asig_sample *time = self->time_stream->data;
    const asig_sample *speed = self->speed_stream->data;

    for (i = 0; i < (self->poly * self->base.bufsize); i++)
    {
        self->buffer_streams[i] = 0.0;
    }

    if (self->to_stop)
    {
        asig_stream_stop(&self->base.stream);
        self->to_stop = 0;
        return;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (!isfinite(time[i]) || time[i] <= 0 || !isfinite(speed[i]))
        {
            continue;
        }

        self->current_time += (self->sample_to_sec * (double)speed[i]);

        if (self->current_time >= self->when)
        {
            self->current_time -= self->when;
            self->when = self->seq[self->tap] * (double)time[i];
            self->buffer_streams[i + self->voice_count * self->base.bufsize] = 1.0;
            self->voice_count++;

            if (self->voice_count >= self->poly)
            {
                self->voice_count = 0;
            }

            self->tap++;

            if (self->tap >= self->seqsize)
            {
                self->tap = 0;

                if (self->newseq == 1)
                {
                    seqer_commit_sequence(self);
                }

                if (self->onlyonce)
                {
                    self->to_stop = 1;
                    return;
                }
            }
        }
    }
}

static void select_kernel(asig_seqer *self)
{
    self->kernel = self->time_stream ? (self->speed_stream ? seqer_generate_aa : seqer_generate_ai) : (self->speed_stream ? seqer_generate_ia : seqer_generate_ii);
}

void asig_seqer_process(asig_seqer *self)
{
    self->kernel(self);
}

static void process_callback(void *object)
{
    asig_seqer_process(object);
}

void asig_seqer_destroy(asig_seqer *self)
{
    if (!self)
    {
        return;
    }

    if (self->sequence_storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->sequence_storage);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_seqer_set_time(asig_seqer *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source ? !asig_stream_is_valid(source, self->base.bufsize) : (!isfinite(value) || value <= 0)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->time = value;
    self->time_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_seqer_set_speed(asig_seqer *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source ? !asig_stream_is_valid(source, self->base.bufsize) : (!isfinite(value))))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->speed = value;
    self->speed_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

const asig_stream *asig_seqer_get_output(const asig_seqer *self, int component, int channel)
{
    if (!self || component < 0 || component >= 1 || channel < 0 || channel >= self->poly)
    {
        return NULL;
    }

    return asig_multi_output_get_output(&self->base, (size_t)component * self->poly + channel);
}

void asig_seqer_reset(asig_seqer *self)
{
    self->current_time = 0;
    self->voice_count = 0;
    self->when = 0;
    self->tap = 0;
}

void asig_seqer_set_onlyonce(asig_seqer *self, int value)
{
    self->onlyonce = value != 0;
}

asig_status asig_seqer_set_seq(asig_seqer *self, const double *sequence, size_t count)
{
    if (!self || !self->base.samples || !sequence || !count || count > INT_MAX ||
        count > SIZE_MAX / (2 * sizeof(double)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!isfinite(sequence[i]) || sequence[i] < 0)
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    size_t capacity = count > (size_t)self->seqsize ? count : (size_t)self->seqsize;
    double *storage = self->base.allocator.alloc(self->base.allocator.context, 2 * capacity * sizeof(double));
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    if (self->seqsize)
    {
        memcpy(storage, self->seq, (size_t)self->seqsize * sizeof(double));
    }

    memcpy(storage + capacity, sequence, count * sizeof(double));
    if (self->sequence_storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->sequence_storage);
    }

    self->sequence_storage = storage;
    self->seq = storage;
    self->pending_seq = storage + capacity;
    self->pending_size = (int)count;
    self->newseq = 1;

    return ASIG_OK;
}

asig_status asig_seqer_init(
    asig_seqer *self,
    double sample_rate,
    int frames,
    int poly,
    const double *sequence,
    size_t count,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (poly <= 0 ||
        frames <= 0 ||
        poly > INT_MAX / frames ||
        !asig_multi_output_size_is_valid(frames, (size_t)poly * 1) ||
        !sequence ||
        !count ||
        count > INT_MAX ||
        count > SIZE_MAX / (2 * sizeof(double)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!isfinite(sequence[i]) || sequence[i] < 0)
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)poly * 1,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->poly = poly;
    self->buffer_streams = self->base.samples + (size_t)0 * poly * frames;
    self->time = 1.0;
    self->speed = 1.0;
    self->sample_to_sec = 1. / sample_rate;
    status = asig_seqer_set_seq(self, sequence, count);
    if (status != ASIG_OK)
    {
        asig_seqer_destroy(self);

        return status;
    }

    seqer_commit_sequence(self);
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_seqer_init_from_server(
    asig_seqer *self,
    const asig_server *server,
    int poly,
    const double *sequence,
    size_t count,
    const asig_allocator *allocator
)
{
    return asig_seqer_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        poly,
        sequence,
        count,
        allocator
    );
}
