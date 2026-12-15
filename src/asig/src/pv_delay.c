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

#include "pv_delay.h"
#include "pv_internal.h"

static void kernel_zero(asig_pv_delay *self)
{
    int i, k, bindel;
    asig_sample binfeed, mg, fr;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *dellist = self->deltable->data;
    int tsize = (int)self->deltable->size;
    asig_sample *feedlist = self->feedtable->data;
    int fsize = (int)self->feedtable->size;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            for (k = 0; k < self->hsize; k++)
            {
                if (k < tsize)
                {
                    bindel = pv_delay_index(dellist[k], self->num_frames);

                    if (bindel < 0)
                    {
                        bindel = 0;
                    }
                    else if (bindel >= self->num_frames)
                    {
                        bindel = self->num_frames - 1;
                    }
                }
                else
                {
                    bindel = 0;
                }

                if (k < fsize)
                {
                    binfeed = feedlist[k];

                    if (binfeed < -1.0)
                    {
                        binfeed = -1.0;
                    }
                    else if (binfeed > 1.0)
                    {
                        binfeed = 1.0;
                    }
                }
                else
                {
                    binfeed = 0;
                }

                bindel = self->framecount - bindel;

                if (bindel < 0)
                {
                    bindel += self->num_frames;
                }

                if (bindel == self->framecount)
                {
                    self->base.pv.magn[self->overcount][k] = magn[self->overcount][k];
                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
                }
                else
                {
                    self->base.pv.magn[self->overcount][k] = mg = self->magn_buf[bindel][k];
                    self->base.pv.freq[self->overcount][k] = fr = self->freq_buf[bindel][k];
                    self->magn_buf[self->framecount][k] = magn[self->overcount][k] + mg * binfeed;
                    self->freq_buf[self->framecount][k] = freq[self->overcount][k] + (fr - freq[self->overcount][k]) * binfeed;
                }
            }

            self->overcount++;

            if (self->overcount >= self->olaps)
            {
                self->overcount = 0;
            }

            self->framecount++;

            if (self->framecount >= self->num_frames)
            {
                self->framecount = 0;
            }
        }
    }
}

static void kernel_scaled(asig_pv_delay *self)
{
    int i, k, bindel, ipart;
    asig_sample binfeed, mg, fr, tfac, ffac, index;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *dellist = self->deltable->data;
    int tsize = (int)self->deltable->size;
    asig_sample *feedlist = self->feedtable->data;
    int fsize = (int)self->feedtable->size;

    tfac = (asig_sample)tsize / self->hsize;
    ffac = (asig_sample)fsize / self->hsize;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            for (k = 0; k < self->hsize; k++)
            {
                index = k * tfac;
                ipart = pv_delay_index(index, tsize);
                bindel = pv_delay_index(
                    dellist[ipart] + (dellist[ipart + 1] - dellist[ipart]) * (index - ipart),
                    self->num_frames
                );

                if (bindel < 0)
                {
                    bindel = 0;
                }
                else if (bindel >= self->num_frames)
                {
                    bindel = self->num_frames - 1;
                }

                index = k * ffac;
                ipart = pv_delay_index(index, fsize);
                binfeed = feedlist[ipart] + (feedlist[ipart + 1] - feedlist[ipart]) * (index - ipart);

                if (binfeed < -1.0)
                {
                    binfeed = -1.0;
                }
                else if (binfeed > 1.0)
                {
                    binfeed = 1.0;
                }

                bindel = self->framecount - bindel;

                if (bindel < 0)
                {
                    bindel += self->num_frames;
                }

                if (bindel == self->framecount)
                {
                    self->base.pv.magn[self->overcount][k] = magn[self->overcount][k];
                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
                }
                else
                {
                    self->base.pv.magn[self->overcount][k] = mg = self->magn_buf[bindel][k];
                    self->base.pv.freq[self->overcount][k] = fr = self->freq_buf[bindel][k];
                    self->magn_buf[self->framecount][k] = magn[self->overcount][k] + mg * binfeed;
                    self->freq_buf[self->framecount][k] = freq[self->overcount][k] + (fr - freq[self->overcount][k]) * binfeed;
                }
            }

            self->overcount++;

            if (self->overcount >= self->olaps)
            {
                self->overcount = 0;
            }

            self->framecount++;

            if (self->framecount >= self->num_frames)
            {
                self->framecount = 0;
            }
        }
    }
}

static void select_kernel(asig_pv_delay *self)
{
    if (self->mode == 0)
    {
        self->process_kernel = kernel_zero;
    }
    else
    {
        self->process_kernel = kernel_scaled;
    }
}

static asig_status prepare_failure(asig_pv_delay *self, const asig_pv_stream *input, asig_status status)
{
    if (input == self->input)
    {
        self->base.pv.valid = 0;
    }

    return status;
}

asig_status asig_pv_delay_prepare_input(asig_pv_delay *self, const asig_pv_stream *input)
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
    double frames_value = self->maxdelay * self->base.sr / hopsize + .5;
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
    asig_pv_delay_process(object);
}

asig_status asig_pv_delay_init(
    asig_pv_delay *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    const asig_table *deltable,
    const asig_table *feedtable,
    double maxdelay,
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

    if (!pv_table_valid(deltable))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->deltable = deltable;
    if (!pv_table_valid(feedtable))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedtable = feedtable;
    if (!isfinite(maxdelay) || !isfinite((asig_sample)maxdelay) || maxdelay <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->maxdelay = (asig_sample)maxdelay;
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
    status = asig_pv_delay_prepare_input(self,input);
    if (status != ASIG_OK)
    {
        asig_pv_delay_destroy(self);
    }

    return status;
}

asig_status asig_pv_delay_init_from_server(
    asig_pv_delay *self,
    const asig_server *server,
    const asig_pv_stream *input,
    const asig_table *deltable,
    const asig_table *feedtable,
    double maxdelay,
    const asig_allocator *allocator
)
{
    return asig_pv_delay_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        deltable,
        feedtable,
        maxdelay,
        allocator
    );
}

asig_status asig_pv_delay_process(asig_pv_delay *self)
{
    if (!self ||
        !asig_pv_stream_is_valid(self->input,self->base.sr,self->base.bufsize) ||
        self->size != self->input->size ||
        self->olaps != self->input->overlaps ||
        !pv_table_valid(self->deltable) ||
        !pv_table_valid(self->feedtable))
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

asig_status asig_pv_delay_set_deltable(asig_pv_delay *self, const asig_table *table)
{
    if (!self || !pv_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->deltable = table;

    return ASIG_OK;
}

asig_status asig_pv_delay_set_feedtable(asig_pv_delay *self, const asig_table *table)
{
    if (!self || !pv_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedtable = table;

    return ASIG_OK;
}

asig_status asig_pv_delay_set_mode(asig_pv_delay *self, int value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->mode = value <= 0 ? 0 : 1;
    select_kernel(self);

    return ASIG_OK;
}

void asig_pv_delay_destroy(asig_pv_delay *self)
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
