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

#include "pv_gate.h"
#include "pv_internal.h"

static void kernel_ii(asig_pv_gate *self)
{
    int i, k;
    asig_sample thresh, damp, mag;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    thresh = self->thresh;
    damp = self->damp;
    thresh = PV_POW(10.0, thresh * 0.05);

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            if (self->inverse == 0)
            {
                for (k = 0; k < self->hsize; k++)
                {
                    mag = magn[self->overcount][k];

                    if (mag < thresh)
                    {
                        self->base.pv.magn[self->overcount][k] = mag * damp;
                    }
                    else
                    {
                        self->base.pv.magn[self->overcount][k] = mag;
                    }

                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
                }
            }
            else
            {
                for (k = 0; k < self->hsize; k++)
                {
                    mag = magn[self->overcount][k];

                    if (mag > thresh)
                    {
                        self->base.pv.magn[self->overcount][k] = mag * damp;
                    }
                    else
                    {
                        self->base.pv.magn[self->overcount][k] = mag;
                    }

                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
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

static void kernel_ai(asig_pv_gate *self)
{
    int i, k;
    asig_sample thresh, damp, mag;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *rvt = self->thresh_stream->data;
    damp = self->damp;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            thresh = rvt[i];
            thresh = PV_POW(10.0, thresh * 0.05);

            if (self->inverse == 0)
            {
                for (k = 0; k < self->hsize; k++)
                {
                    mag = magn[self->overcount][k];

                    if (mag < thresh)
                    {
                        self->base.pv.magn[self->overcount][k] = mag * damp;
                    }
                    else
                    {
                        self->base.pv.magn[self->overcount][k] = mag;
                    }

                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
                }
            }
            else
            {
                for (k = 0; k < self->hsize; k++)
                {
                    mag = magn[self->overcount][k];

                    if (mag > thresh)
                    {
                        self->base.pv.magn[self->overcount][k] = mag * damp;
                    }
                    else
                    {
                        self->base.pv.magn[self->overcount][k] = mag;
                    }

                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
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

static void kernel_ia(asig_pv_gate *self)
{
    int i, k;
    asig_sample thresh, damp, mag;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    thresh = self->thresh;
    asig_sample *dmp = self->damp_stream->data;
    thresh = PV_POW(10.0, thresh * 0.05);

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            damp = dmp[i];

            if (self->inverse == 0)
            {
                for (k = 0; k < self->hsize; k++)
                {
                    mag = magn[self->overcount][k];

                    if (mag < thresh)
                    {
                        self->base.pv.magn[self->overcount][k] = mag * damp;
                    }
                    else
                    {
                        self->base.pv.magn[self->overcount][k] = mag;
                    }

                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
                }
            }
            else
            {
                for (k = 0; k < self->hsize; k++)
                {
                    mag = magn[self->overcount][k];

                    if (mag > thresh)
                    {
                        self->base.pv.magn[self->overcount][k] = mag * damp;
                    }
                    else
                    {
                        self->base.pv.magn[self->overcount][k] = mag;
                    }

                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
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

static void kernel_aa(asig_pv_gate *self)
{
    int i, k;
    asig_sample thresh, damp, mag;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *rvt = self->thresh_stream->data;
    asig_sample *dmp = self->damp_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->size - 1))
        {
            thresh = rvt[i];
            thresh = PV_POW(10.0, thresh * 0.05);
            damp = dmp[i];

            if (self->inverse == 0)
            {
                for (k = 0; k < self->hsize; k++)
                {
                    mag = magn[self->overcount][k];

                    if (mag < thresh)
                    {
                        self->base.pv.magn[self->overcount][k] = mag * damp;
                    }
                    else
                    {
                        self->base.pv.magn[self->overcount][k] = mag;
                    }

                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
                }
            }
            else
            {
                for (k = 0; k < self->hsize; k++)
                {
                    mag = magn[self->overcount][k];

                    if (mag > thresh)
                    {
                        self->base.pv.magn[self->overcount][k] = mag * damp;
                    }
                    else
                    {
                        self->base.pv.magn[self->overcount][k] = mag;
                    }

                    self->base.pv.freq[self->overcount][k] = freq[self->overcount][k];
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

static void select_kernel(asig_pv_gate *self)
{
    int procmode;
    procmode = (self->thresh_stream != NULL) + (self->damp_stream != NULL) * 10;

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

static asig_status prepare_failure(asig_pv_gate *self, const asig_pv_stream *input, asig_status status)
{
    if (input == self->input)
    {
        self->base.pv.valid = 0;
    }

    return status;
}

asig_status asig_pv_gate_prepare_input(asig_pv_gate *self, const asig_pv_stream *input)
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
    asig_pv_gate_process(object);
}

asig_status asig_pv_gate_init(
    asig_pv_gate *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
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

    self->thresh = -20;
    self->damp = 0;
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
    status = asig_pv_gate_prepare_input(self,input);
    if (status != ASIG_OK)
    {
        asig_pv_gate_destroy(self);
    }

    return status;
}

asig_status asig_pv_gate_init_from_server(
    asig_pv_gate *self,
    const asig_server *server,
    const asig_pv_stream *input,
    const asig_allocator *allocator
)
{
    return asig_pv_gate_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

asig_status asig_pv_gate_process(asig_pv_gate *self)
{
    if (!self ||
        !asig_pv_stream_is_valid(self->input,self->base.sr,self->base.bufsize) ||
        self->size != self->input->size ||
        self->olaps != self->input->overlaps ||
        (self->thresh_stream && !asig_stream_is_valid(
        self->thresh_stream,
        self->base.bufsize
    )) || (self->damp_stream && !asig_stream_is_valid(
        self->damp_stream,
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

asig_status asig_pv_gate_set_thresh(asig_pv_gate *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->thresh = value;
    self->thresh_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_pv_gate_set_damp(asig_pv_gate *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->damp = value;
    self->damp_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_pv_gate_set_inverse(asig_pv_gate *self, int value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->inverse = value;
    select_kernel(self);

    return ASIG_OK;
}

void asig_pv_gate_destroy(asig_pv_gate *self)
{
    if (!self)
    {
        return;
    }

    if (self->workspace)
    {
        self->base.allocator.free(self->base.allocator.context,self->workspace);
    }

    asig_pv_object_destroy(&self->base);
    memset(self,0,sizeof(*self));
}
