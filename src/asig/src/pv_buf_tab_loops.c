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

#include "pv_buf_tab_loops.h"
#include "pv_internal.h"

static void kernel(asig_pv_buf_tab_loops *self)
{
    int i, k, frame;
    asig_sample pos;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;

    asig_sample *spds = self->speed->data;
    int splen = (int)self->speed->size;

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
                    self->base.pv.magn[self->overcount][k] = 0.0;
                    self->base.pv.freq[self->overcount][k] = 0.0;
                }

                self->framecount++;
            }
            else
            {
                for (k = 0; k < self->hsize; k++)
                {
                    pos = isfinite(self->pointers[k]) ? self->pointers[k] : 0;
                    frame = pv_delay_index(pos * (self->num_frames - 1), self->num_frames);
                    self->base.pv.magn[self->overcount][k] = self->magn_buf[frame][k];
                    self->base.pv.freq[self->overcount][k] = self->freq_buf[frame][k];

                    if (k < splen)
                    {
                        pos += self->one_on_num_frames * spds[k];

                        if (pos < 0.0)
                        {
                            pos += 1.0;
                        }
                        else if (pos >= 1.0)
                        {
                            pos -= 1.0;
                        }

                        if (pos < 0.0 || pos >= 1.0)
                        {
                            pos = PV_FMOD(pos, 1.0);
                            if (pos < 0.0)
                            {
                                pos += 1.0;
                            }

                            /* Negative remainders can round up to the endpoint. */
                            if (pos >= 1.0)
                            {
                                pos = 0.0;
                            }
                        }
                    }

                    self->pointers[k] = isfinite(pos) ? pos : 0;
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

static void select_kernel(asig_pv_buf_tab_loops *self)
{
    self->process_kernel = kernel;
}

static asig_status prepare_failure(asig_pv_buf_tab_loops *self, const asig_pv_stream *input, asig_status status)
{
    if (input == self->input)
    {
        self->base.pv.valid = 0;
    }

    return status;
}

asig_status asig_pv_buf_tab_loops_prepare_input(asig_pv_buf_tab_loops *self, const asig_pv_stream *input)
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
    if ((size_t)hsize > SIZE_MAX / sizeof(asig_sample) - samples)
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    samples += (size_t)hsize;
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
    self->pointers = workspace+offset;
    offset += hsize;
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
    self->one_on_num_frames = 1.0/num_frames;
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
    asig_pv_buf_tab_loops_process(object);
}

asig_status asig_pv_buf_tab_loops_init(
    asig_pv_buf_tab_loops *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    const asig_table *speed,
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

    if (!pv_table_valid(speed))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->speed = speed;
    if (!isfinite(length) || !isfinite((asig_sample)length) || length <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->length = (asig_sample)length;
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
    status = asig_pv_buf_tab_loops_prepare_input(self,input);
    if (status != ASIG_OK)
    {
        asig_pv_buf_tab_loops_destroy(self);
    }

    return status;
}

asig_status asig_pv_buf_tab_loops_init_from_server(
    asig_pv_buf_tab_loops *self,
    const asig_server *server,
    const asig_pv_stream *input,
    const asig_table *speed,
    double length,
    const asig_allocator *allocator
)
{
    return asig_pv_buf_tab_loops_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        speed,
        length,
        allocator
    );
}

asig_status asig_pv_buf_tab_loops_process(asig_pv_buf_tab_loops *self)
{
    if (!self ||
        !asig_pv_stream_is_valid(self->input,self->base.sr,self->base.bufsize) ||
        self->size != self->input->size ||
        self->olaps != self->input->overlaps ||
        !pv_table_valid(self->speed))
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

asig_status asig_pv_buf_tab_loops_set_speed(asig_pv_buf_tab_loops *self, const asig_table *table)
{
    if (!self || !pv_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->speed = table;

    return ASIG_OK;
}

void asig_pv_buf_tab_loops_reset(asig_pv_buf_tab_loops *self)
{
    memset(self->pointers,0,(size_t)self->hsize*sizeof(asig_sample));
}

void asig_pv_buf_tab_loops_rewind(asig_pv_buf_tab_loops *self)
{
    self->framecount = 0;
    asig_pv_buf_tab_loops_reset(self);
}

void asig_pv_buf_tab_loops_destroy(asig_pv_buf_tab_loops *self)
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
