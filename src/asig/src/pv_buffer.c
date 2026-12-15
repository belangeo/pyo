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

#include "pv_buffer.h"
#include "pv_internal.h"

static void kernel_i(asig_pv_buffer *self)
{
    int i, k, frame, indexi;
    asig_sample index, pitch;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *ind = self->index_stream->data;
    pitch = self->pitch;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            if (self->framecount < self->num_frames)
            {
                for (k = 0; k < self->hsize; k++)
                {
                    self->magn_buf[self->framecount][k] = magn[self->overcount][k];
                    self->freq_buf[self->framecount][k] = freq[self->overcount][k];
                }

                self->framecount++;
            }

            for (k = 0; k < self->hsize; k++)
            {
                self->base.pv.magn[self->overcount][k] = 0.0;
                self->base.pv.freq[self->overcount][k] = 0.0;
            }

            index = ind[i];

            if (index < 0.0)
            {
                index = 0.0;
            }
            else if (index >= 1.0)
            {
                index = 1.0;
            }

            frame = pv_delay_index(index * self->num_frames, self->num_frames);

            for (k = 0; k < self->hsize; k++)
            {
                indexi = pv_bin_index(k * pitch, self->hsize);

                if (indexi >= 0 && indexi < self->hsize)
                {
                    self->base.pv.magn[self->overcount][indexi] += self->magn_buf[frame][k];
                    self->base.pv.freq[self->overcount][indexi] = self->freq_buf[frame][k] * pitch;
                }
            }

            self->overcount++;

            if (self->overcount >= self->olaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void kernel_a(asig_pv_buffer *self)
{
    int i, k, frame, indexi;
    asig_sample index, pitch;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *ind = self->index_stream->data;
    asig_sample *pit = self->pitch_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            if (self->framecount < self->num_frames)
            {
                for (k = 0; k < self->hsize; k++)
                {
                    self->magn_buf[self->framecount][k] = magn[self->overcount][k];
                    self->freq_buf[self->framecount][k] = freq[self->overcount][k];
                }

                self->framecount++;
            }

            for (k = 0; k < self->hsize; k++)
            {
                self->base.pv.magn[self->overcount][k] = 0.0;
                self->base.pv.freq[self->overcount][k] = 0.0;
            }

            index = ind[i];
            pitch = pit[i];

            if (index < 0.0)
            {
                index = 0.0;
            }
            else if (index >= 1.0)
            {
                index = 1.0;
            }

            frame = pv_delay_index(index * self->num_frames, self->num_frames);

            for (k = 0; k < self->hsize; k++)
            {
                indexi = pv_bin_index(k * pitch, self->hsize);

                if (indexi >= 0 && indexi < self->hsize)
                {
                    self->base.pv.magn[self->overcount][indexi] += self->magn_buf[frame][k];
                    self->base.pv.freq[self->overcount][indexi] = self->freq_buf[frame][k] * pitch;
                }
            }

            self->overcount++;

            if (self->overcount >= self->olaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void select_kernel(asig_pv_buffer *self)
{
    int procmode;
    procmode = (self->pitch_stream != NULL);

    switch (procmode)
    {
        case 0:
            self->process_kernel = kernel_i;
            break;

        case 1:
            self->process_kernel = kernel_a;
            break;
    }
}

static asig_status prepare_failure(asig_pv_buffer *self, const asig_pv_stream *input, asig_status status)
{
    if (input == self->input)
    {
        self->base.pv.valid = 0;
    }

    return status;
}

asig_status asig_pv_buffer_prepare_input(asig_pv_buffer *self, const asig_pv_stream *input)
{
    if (!self || !asig_pv_stream_is_valid(input, self->base.sr, self->base.bufsize))
    {
        return self ? prepare_failure(self, input, ASIG_INVALID_ARGUMENT) : ASIG_INVALID_ARGUMENT;
    }

    if (self->size == input->size && self->olaps == input->overlaps && !self->update)
    {
        self->input = input;
        return ASIG_OK;
    }

    int hsize = input->size/2;
    int hopsize = input->size/input->overlaps;
    double frames_value = self->length * self->base.sr / hopsize + .5;
    if (!isfinite(frames_value) || frames_value < 1 || frames_value > INT_MAX)
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    int num_frames = (int)frames_value;
    if ((size_t)num_frames > SIZE_MAX / (2*sizeof(asig_sample *)) ||
        (size_t)num_frames > SIZE_MAX / ((size_t)hsize*2*sizeof(asig_sample)))
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    size_t samples = 0;
    size_t history_samples = (size_t)num_frames * (size_t)hsize * 2;
    if (history_samples > SIZE_MAX / sizeof(asig_sample) - samples)
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    samples += history_samples;
    asig_sample *workspace = NULL;
    if (samples)
    {
        workspace = self->base.allocator.alloc(self->base.allocator.context,samples*sizeof(asig_sample));
        if (!workspace)
        {
            return prepare_failure(self,input,ASIG_OUT_OF_MEMORY);
        }

        memset(workspace,0,samples*sizeof(asig_sample));
    }

    asig_sample **rows = self->base.allocator.alloc(self->base.allocator.context,(size_t)num_frames*2*sizeof(*rows));
    if (!rows)
    {
        self->base.allocator.free(self->base.allocator.context,workspace);
        return prepare_failure(self,input,ASIG_OUT_OF_MEMORY);
    }

    asig_status status = asig_pv_object_resize(&self->base,input->size,input->overlaps);
    if (status != ASIG_OK)
    {
        self->base.allocator.free(self->base.allocator.context,workspace);
        self->base.allocator.free(self->base.allocator.context,rows);
        return prepare_failure(self,input,status);
    }

    self->base.allocator.free(self->base.allocator.context,self->workspace);
    self->workspace = workspace;
    size_t offset = 0;
    self->base.allocator.free(self->base.allocator.context,self->history_rows);
    self->history_rows = rows;
    self->magn_buf = rows;
    self->freq_buf = rows+num_frames;
    for (int i = 0; i < num_frames; i++)
    {
        self->magn_buf[i] = workspace+offset+(size_t)i*hsize;
        self->freq_buf[i] = workspace+offset+((size_t)num_frames+(size_t)i)*hsize;
    }

    self->num_frames = num_frames;
    self->framecount = 0;
    self->size = input->size;
    self->olaps = input->overlaps;
    self->hsize = hsize;
    self->hopsize = hopsize;
    self->overcount = 0;
    self->update = 0;
    self->input = input;

    return ASIG_OK;
}

static void process_callback(void *object)
{
    asig_pv_buffer_process(object);
}

asig_status asig_pv_buffer_init(
    asig_pv_buffer *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    const asig_stream *index,
    double length,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self,0,sizeof(*self));
    if (!asig_pv_stream_is_valid(input,sample_rate,frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!asig_stream_is_valid(index,frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->index_stream = index;
    if (!isfinite(length) || !isfinite((asig_sample)length) || length <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->length = (asig_sample)length;
    self->pitch = 1;
    asig_status status = asig_pv_object_init(
        &self->base,
        sample_rate,
        frames,
        input->size,
        input->overlaps,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    select_kernel(self);
    status = asig_pv_buffer_prepare_input(self,input);
    if (status != ASIG_OK)
    {
        asig_pv_buffer_destroy(self);
    }

    return status;
}

asig_status asig_pv_buffer_init_from_server(
    asig_pv_buffer *self,
    const asig_server *server,
    const asig_pv_stream *input,
    const asig_stream *index,
    double length,
    const asig_allocator *allocator
)
{
    return asig_pv_buffer_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        index,
        length,
        allocator
    );
}

asig_status asig_pv_buffer_process(asig_pv_buffer *self)
{
    if (!self ||
        !asig_pv_stream_is_valid(self->input,self->base.sr,self->base.bufsize) ||
        self->size != self->input->size ||
        self->olaps != self->input->overlaps ||
        (self->pitch_stream && !asig_stream_is_valid(
        self->pitch_stream,
        self->base.bufsize
    )) || !asig_stream_is_valid(
        self->index_stream,
        self->base.bufsize
    ))
    {
        if (self)
        {
            self->base.pv.valid = 0;
        }

        return ASIG_INVALID_ARGUMENT;
    }

    self->process_kernel(self);
    self->base.pv.valid = 1;

    return ASIG_OK;
}

asig_status asig_pv_buffer_set_pitch(asig_pv_buffer *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pitch = value;
    self->pitch_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_pv_buffer_set_index(asig_pv_buffer *self, const asig_stream *source)
{
    if (!self || !asig_stream_is_valid(source,self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->index_stream = source;

    return ASIG_OK;
}

asig_status asig_pv_buffer_set_length(asig_pv_buffer *self, double value)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || value <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_sample previous = self->length;
    int previous_valid = self->base.pv.valid;
    self->length = (asig_sample)value;
    self->update = 1;
    asig_status status = asig_pv_buffer_prepare_input(self,self->input);
    if (status != ASIG_OK)
    {
        self->length = previous;
        self->update = 0;
        self->base.pv.valid = previous_valid;
    }

    return status;
}

void asig_pv_buffer_rewind(asig_pv_buffer *self)
{
    self->framecount = 0;
}

void asig_pv_buffer_destroy(asig_pv_buffer *self)
{
    if (!self)
    {
        return;
    }

    if (self->workspace)
    {
        self->base.allocator.free(self->base.allocator.context,self->workspace);
    }

    if (self->history_rows)
    {
        self->base.allocator.free(self->base.allocator.context,self->history_rows);
    }

    asig_pv_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
