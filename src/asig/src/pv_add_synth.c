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

#include "pv_add_synth.h"
#include "pv_internal.h"

static void kernel_i(asig_pv_add_synth *self)
{
    int i, k, n, bin, ipart;
    asig_sample pitch, tamp, tfreq, inca, incf, ratio, fpart;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    pitch = self->pitch;

    ratio = 8192.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = self->outbuf[count[i] - self->input_latency];

        if (count[i] >= (self->size - 1))
        {
            for (n = 0; n < self->hopsize; n++)
            {
                self->outbuf[n] = 0.0;
            }

            for (k = 0; k < self->num; k++)
            {
                bin = k * self->inc + self->first;

                if (bin < self->hsize)
                {
                    tamp = magn[self->overcount][bin];
                    tfreq = freq[self->overcount][bin] * pitch;
                    inca = (tamp - self->amp[k]) / self->hopsize;
                    incf = (tfreq - self->freq[k]) / self->hopsize;

                    for (n = 0; n < self->hopsize; n++)
                    {
                        self->ppos[k] += self->freq[k] * ratio;

                        self->ppos[k] = pv_wrap(self->ppos[k], 8192);

                        ipart = (int)self->ppos[k];
                        fpart = self->ppos[k] - ipart;
                        self->outbuf[n] += self->amp[k] * (self->table[ipart] + (self->table[ipart + 1] - self->table[ipart]) * fpart);
                        self->amp[k] += inca;
                        self->freq[k] += incf;
                    }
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

static void kernel_a(asig_pv_add_synth *self)
{
    int i, k, n, bin, ipart;
    asig_sample pitch, tamp, tfreq, inca, incf, ratio, fpart;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *pit = self->pitch_stream->data;

    ratio = 8192.0 / self->base.sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = self->outbuf[count[i] - self->input_latency];

        if (count[i] >= (self->size - 1))
        {
            pitch = pit[i];

            for (n = 0; n < self->hopsize; n++)
            {
                self->outbuf[n] = 0.0;
            }

            for (k = 0; k < self->num; k++)
            {
                bin = k * self->inc + self->first;

                if (bin < self->hsize)
                {
                    tamp = magn[self->overcount][bin];
                    tfreq = freq[self->overcount][bin] * pitch;
                    inca = (tamp - self->amp[k]) / self->hopsize;
                    incf = (tfreq - self->freq[k]) / self->hopsize;

                    for (n = 0; n < self->hopsize; n++)
                    {
                        self->ppos[k] += self->freq[k] * ratio;

                        self->ppos[k] = pv_wrap(self->ppos[k], 8192);

                        ipart = (int)self->ppos[k];
                        fpart = self->ppos[k] - ipart;
                        self->outbuf[n] += self->amp[k] * (self->table[ipart] + (self->table[ipart + 1] - self->table[ipart]) * fpart);
                        self->amp[k] += inca;
                        self->freq[k] += incf;
                    }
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

static void select_kernel(asig_pv_add_synth *self)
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

static asig_status prepare_failure(asig_pv_add_synth *self, const asig_pv_stream *input, asig_status status)
{
    if (input == self->input && !self->update && self->base.data)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
    }

    return status;
}

asig_status asig_pv_add_synth_prepare_input(asig_pv_add_synth *self, const asig_pv_stream *input)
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

    if (self->num < 1 || self->first < 0 || self->inc < 1 ||
        self->inc > (INT_MAX-self->first)/self->num ||
        self->num*self->inc+self->first > INT_MAX/input->size)
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    int hsize = input->size/2;
    int hopsize = input->size/input->overlaps;
    size_t samples = 0;
    if ((size_t)self->num > SIZE_MAX / sizeof(asig_sample) - samples)
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    samples += (size_t)self->num;
    if ((size_t)self->num > SIZE_MAX / sizeof(asig_sample) - samples)
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    samples += (size_t)self->num;
    if ((size_t)self->num > SIZE_MAX / sizeof(asig_sample) - samples)
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    samples += (size_t)self->num;
    if ((size_t)hopsize > SIZE_MAX / sizeof(asig_sample) - samples)
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    samples += (size_t)hopsize;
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

    self->base.allocator.free(self->base.allocator.context,self->workspace);
    self->workspace = workspace;
    size_t offset = 0;
    self->ppos = workspace+offset;
    offset += self->num;
    self->amp = workspace+offset;
    offset += self->num;
    self->freq = workspace+offset;
    offset += self->num;
    self->outbuf = workspace+offset;
    offset += hopsize;
    for (int i = 0; i < self->num; i++)
    {
        self->freq[i] = (i*self->inc+self->first)*input->size/self->base.sr;
    }

    self->size = input->size;
    self->olaps = input->overlaps;
    self->hsize = hsize;
    self->hopsize = hopsize;
    self->overcount = 0;
    self->update = 0;
    self->input = input;
    self->input_latency = self->size-self->hopsize;

    return ASIG_OK;
}

static void process_callback(void *object)
{
    asig_pv_add_synth_process(object);
}

asig_status asig_pv_add_synth_init(
    asig_pv_add_synth *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    int num,
    int first,
    int inc,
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

    if (num < 1 ||
        first < 0 ||
        inc < 1 ||
        num > INT_MAX/input->size ||
        first > INT_MAX/input->size ||
        inc > (INT_MAX-first)/num)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->num = num;
    self->first = first;
    self->inc = inc;
    self->pitch = 1;
    asig_status status = asig_object_init(&self->base,sample_rate,frames,&selected,process_callback,self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->table = selected.alloc(selected.context,8193*sizeof(asig_sample));
    if (!self->table)
    {
        asig_pv_add_synth_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    for (int i = 0; i < 8192; i++)
    {
        self->table[i] = (asig_sample)PV_SIN(PV_TWO_PI*i/8192.0);
    }

    self->table[8192] = 0;
    select_kernel(self);
    status = asig_pv_add_synth_prepare_input(self,input);
    if (status != ASIG_OK)
    {
        asig_pv_add_synth_destroy(self);
    }

    return status;
}

asig_status asig_pv_add_synth_init_from_server(
    asig_pv_add_synth *self,
    const asig_server *server,
    const asig_pv_stream *input,
    int num,
    int first,
    int inc,
    const asig_allocator *allocator
)
{
    return asig_pv_add_synth_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        num,
        first,
        inc,
        allocator
    );
}

asig_status asig_pv_add_synth_process(asig_pv_add_synth *self)
{
    if (!self ||
        !asig_pv_stream_is_valid(self->input,self->base.sr,self->base.bufsize) ||
        self->size != self->input->size ||
        self->olaps != self->input->overlaps ||
        (self->pitch_stream && !asig_stream_is_valid(
        self->pitch_stream,
        self->base.bufsize
    )))
    {
        if (self)
        {
            if (self->base.data)
            {
                memset(self->base.data,0,(size_t)self->base.bufsize*sizeof(asig_sample));
            }
        }

        return ASIG_INVALID_ARGUMENT;
    }

    self->process_kernel(self);
    self->base.postprocess(&self->base);

    return ASIG_OK;
}

asig_status asig_pv_add_synth_set_pitch(asig_pv_add_synth *self, double value, const asig_stream *source)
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

asig_status asig_pv_add_synth_set_partials(asig_pv_add_synth *self, int num, int first, int inc)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    num = num < 1 ? 1 : num > self->hsize ? self->hsize : num;
    first = first < 0 ? 0 : first > self->hsize ? self->hsize : first;
    inc = inc < 1 ? 1 : inc > self->hsize ? self->hsize : inc;
    if (inc > (INT_MAX-first)/num || (num*inc+first) > INT_MAX/self->size)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int previous_num = self->num, previous_first = self->first, previous_inc = self->inc;
    self->num = num; self->first = first; self->inc = inc; self->update = 1;
    asig_status status = asig_pv_add_synth_prepare_input(self,self->input);
    if (status != ASIG_OK)
    {
        self->num = previous_num;
        self->first = previous_first;
        self->inc = previous_inc;
        self->update = 0;
    }

    return status;
}

void asig_pv_add_synth_destroy(asig_pv_add_synth *self)
{
    if (!self)
    {
        return;
    }

    if (self->workspace)
    {
        self->base.allocator.free(self->base.allocator.context,self->workspace);
    }

    if (self->table)
    {
        self->base.allocator.free(self->base.allocator.context,self->table);
    }

    asig_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
