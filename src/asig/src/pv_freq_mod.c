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

#include "pv_freq_mod.h"
#include "pv_internal.h"
#include "pv_modulation.h"

static void kernel_ii(asig_pv_freq_mod *self)
{
    int i, k, nbin;
    asig_sample bfreq, spread, pos, nfreq, freqPerBin, depth;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    bfreq = self->basefreq;
    spread = self->spread;
    spread *= 0.001;
    spread += 1.0;

    if (self->depth_stream == NULL)
    {
        depth = self->depth;
    }
    else
    {
        depth = self->depth_stream->data[0];
    }

    if (depth < 0)
    {
        depth = 0.0;
    }
    else if (depth > 1)
    {
        depth = 1.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            freqPerBin = self->base.sr / self->size;

            for (k = 0; k < self->hsize; k++)
            {
                self->base.pv.magn[self->overcount][k] = self->base.pv.freq[self->overcount][k] = 0.0;
            }

            for (k = 0; k < self->hsize; k++)
            {
                pos = isfinite(self->pointers[k]) ? self->pointers[k] : 0;
                nfreq = freq[self->overcount][k] * (self->table[(int)pos] * depth + 1.0);
                nbin = pv_bin_index(nfreq / freqPerBin, self->hsize);

                if (nbin > 0 && nbin < self->hsize)
                {
                    self->base.pv.magn[self->overcount][nbin] += magn[self->overcount][k];
                    self->base.pv.freq[self->overcount][nbin] = nfreq;
                }

                pos += bfreq * PV_POW(spread, k) * self->factor;

                pos = pv_wrap(pos, 8192);

                self->pointers[k] = isfinite(pos) ? pos : 0;
            }

            self->overcount++;

            if (self->overcount >= self->olaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void kernel_ai(asig_pv_freq_mod *self)
{
    int i, k, nbin;
    asig_sample bfreq, spread, pos, nfreq, freqPerBin, depth;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *bf = self->basefreq_stream->data;
    spread = self->spread;
    spread *= 0.001;
    spread += 1.0;

    if (self->depth_stream == NULL)
    {
        depth = self->depth;
    }
    else
    {
        depth = self->depth_stream->data[0];
    }

    if (depth < 0)
    {
        depth = 0.0;
    }
    else if (depth > 1)
    {
        depth = 1.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            bfreq = bf[i];
            freqPerBin = self->base.sr / self->size;

            for (k = 0; k < self->hsize; k++)
            {
                self->base.pv.magn[self->overcount][k] = self->base.pv.freq[self->overcount][k] = 0.0;
            }

            for (k = 0; k < self->hsize; k++)
            {
                pos = isfinite(self->pointers[k]) ? self->pointers[k] : 0;
                nfreq = freq[self->overcount][k] * (self->table[(int)pos] * depth + 1.0);
                nbin = pv_bin_index(nfreq / freqPerBin, self->hsize);

                if (nbin > 0 && nbin < self->hsize)
                {
                    self->base.pv.magn[self->overcount][nbin] += magn[self->overcount][k];
                    self->base.pv.freq[self->overcount][nbin] = nfreq;
                }

                pos += bfreq * PV_POW(spread, k) * self->factor;

                pos = pv_wrap(pos, 8192);

                self->pointers[k] = isfinite(pos) ? pos : 0;
            }

            self->overcount++;

            if (self->overcount >= self->olaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void kernel_ia(asig_pv_freq_mod *self)
{
    int i, k, nbin;
    asig_sample bfreq, spread, pos, nfreq, freqPerBin, depth;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    bfreq = self->basefreq;
    asig_sample *sp = self->spread_stream->data;

    if (self->depth_stream == NULL)
    {
        depth = self->depth;
    }
    else
    {
        depth = self->depth_stream->data[0];
    }

    if (depth < 0)
    {
        depth = 0.0;
    }
    else if (depth > 1)
    {
        depth = 1.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            spread = sp[i];
            spread *= 0.001;
            spread += 1.0;
            freqPerBin = self->base.sr / self->size;

            for (k = 0; k < self->hsize; k++)
            {
                self->base.pv.magn[self->overcount][k] = self->base.pv.freq[self->overcount][k] = 0.0;
            }

            for (k = 0; k < self->hsize; k++)
            {
                pos = isfinite(self->pointers[k]) ? self->pointers[k] : 0;
                nfreq = freq[self->overcount][k] * (self->table[(int)pos] * depth + 1.0);
                nbin = pv_bin_index(nfreq / freqPerBin, self->hsize);

                if (nbin > 0 && nbin < self->hsize)
                {
                    self->base.pv.magn[self->overcount][nbin] += magn[self->overcount][k];
                    self->base.pv.freq[self->overcount][nbin] = nfreq;
                }

                pos += bfreq * PV_POW(spread, k) * self->factor;

                pos = pv_wrap(pos, 8192);

                self->pointers[k] = isfinite(pos) ? pos : 0;
            }

            self->overcount++;

            if (self->overcount >= self->olaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void kernel_aa(asig_pv_freq_mod *self)
{
    int i, k, nbin;
    asig_sample bfreq, spread, pos, nfreq, freqPerBin, depth;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *bf = self->basefreq_stream->data;
    asig_sample *sp = self->spread_stream->data;

    if (self->depth_stream == NULL)
    {
        depth = self->depth;
    }
    else
    {
        depth = self->depth_stream->data[0];
    }

    if (depth < 0)
    {
        depth = 0.0;
    }
    else if (depth > 1)
    {
        depth = 1.0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            bfreq = bf[i];
            spread = sp[i];
            spread *= 0.001;
            spread += 1.0;
            freqPerBin = self->base.sr / self->size;

            for (k = 0; k < self->hsize; k++)
            {
                self->base.pv.magn[self->overcount][k] = self->base.pv.freq[self->overcount][k] = 0.0;
            }

            for (k = 0; k < self->hsize; k++)
            {
                pos = isfinite(self->pointers[k]) ? self->pointers[k] : 0;
                nfreq = freq[self->overcount][k] * (self->table[(int)pos] * depth + 1.0);
                nbin = pv_bin_index(nfreq / freqPerBin, self->hsize);

                if (nbin > 0 && nbin < self->hsize)
                {
                    self->base.pv.magn[self->overcount][nbin] += magn[self->overcount][k];
                    self->base.pv.freq[self->overcount][nbin] = nfreq;
                }

                pos += bfreq * PV_POW(spread, k) * self->factor;

                pos = pv_wrap(pos, 8192);

                self->pointers[k] = isfinite(pos) ? pos : 0;
            }

            self->overcount++;

            if (self->overcount >= self->olaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void select_kernel(asig_pv_freq_mod *self)
{
    int procmode;
    procmode = (self->basefreq_stream != NULL) + (self->spread_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process_kernel = kernel_ii;
            break;

        case 1:
            self->process_kernel = kernel_ai;
            break;

        case 10:
            self->process_kernel = kernel_ia;
            break;

        case 11:
            self->process_kernel = kernel_aa;
            break;
    }
}

static asig_status prepare_failure(asig_pv_freq_mod *self, const asig_pv_stream *input, asig_status status)
{
    if (input == self->input)
    {
        self->base.pv.valid = 0;
    }

    return status;
}

asig_status asig_pv_freq_mod_prepare_input(asig_pv_freq_mod *self, const asig_pv_stream *input)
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
    size_t samples = 0;
    if ((size_t)hsize > SIZE_MAX / sizeof(asig_sample) - samples)
    {
        return prepare_failure(self,input,ASIG_INVALID_ARGUMENT);
    }

    samples += (size_t)hsize;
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

    asig_status status = asig_pv_object_resize(&self->base,input->size,input->overlaps);
    if (status != ASIG_OK)
    {
        self->base.allocator.free(self->base.allocator.context,workspace);
        return prepare_failure(self,input,status);
    }

    self->base.allocator.free(self->base.allocator.context,self->workspace);
    self->workspace = workspace;
    size_t offset = 0;
    self->pointers = workspace+offset;
    offset += hsize;
    self->factor = 8192.0/(self->base.sr/hopsize);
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
    asig_pv_freq_mod_process(object);
}

asig_status asig_pv_freq_mod_init(
    asig_pv_freq_mod *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    int shape,
    uint32_t *random_state,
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

    self->seed = 1;
    self->random_state = random_state;
    self->basefreq = 1;
    self->spread = 0;
    self->depth = 0.1;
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

    self->table = selected.alloc(selected.context,8193*sizeof(asig_sample));
    if (!self->table)
    {
        asig_pv_freq_mod_destroy(self);
        return ASIG_OUT_OF_MEMORY;
    }

    asig_pv_modulation_fill(self->table,shape,random_state ? random_state : &self->seed);
    select_kernel(self);
    status = asig_pv_freq_mod_prepare_input(self,input);
    if (status != ASIG_OK)
    {
        asig_pv_freq_mod_destroy(self);
    }

    return status;
}

asig_status asig_pv_freq_mod_init_from_server(
    asig_pv_freq_mod *self,
    const asig_server *server,
    const asig_pv_stream *input,
    int shape,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_pv_freq_mod_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        shape,
        random_state,
        allocator
    );
}

asig_status asig_pv_freq_mod_process(asig_pv_freq_mod *self)
{
    if (!self ||
        !asig_pv_stream_is_valid(self->input,self->base.sr,self->base.bufsize) ||
        self->size != self->input->size ||
        self->olaps != self->input->overlaps ||
        (self->basefreq_stream && !asig_stream_is_valid(
        self->basefreq_stream,
        self->base.bufsize
    )) || (self->spread_stream && !asig_stream_is_valid(
        self->spread_stream,
        self->base.bufsize
    )) || (self->depth_stream && !asig_stream_is_valid(
        self->depth_stream,
        self->base.bufsize
    )))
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

asig_status asig_pv_freq_mod_set_basefreq(asig_pv_freq_mod *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->basefreq = value;
    self->basefreq_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_pv_freq_mod_set_spread(asig_pv_freq_mod *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->spread = value;
    self->spread_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_pv_freq_mod_set_depth(asig_pv_freq_mod *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->depth = value;
    self->depth_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

void asig_pv_freq_mod_set_shape(asig_pv_freq_mod *self, int shape)
{
    asig_pv_modulation_fill(self->table,shape,self->random_state ? self->random_state : &self->seed);
}

void asig_pv_freq_mod_reset(asig_pv_freq_mod *self)
{
    memset(self->pointers,0,(size_t)self->hsize*sizeof(asig_sample));
}

void asig_pv_freq_mod_set_random_state(asig_pv_freq_mod *self, uint32_t *state)
{
    self->random_state = state;
}

void asig_pv_freq_mod_destroy(asig_pv_freq_mod *self)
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

    asig_pv_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
