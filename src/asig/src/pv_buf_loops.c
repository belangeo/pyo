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

#include "pv_buf_loops.h"
#include "pv_internal.h"

static void set_speeds(asig_pv_buf_loops *self, asig_sample low, asig_sample high)
{
    int i;
    asig_sample tmp;

    switch (self->mode)
    {
        case 0: /* linear */
            tmp = (high - low) / self->hsize;

            for (i = 0; i < self->hsize; i++)
            {
                self->speeds[i] = low + i * tmp;
            }

            break;

        case 1: /* exponential */
            tmp = high - low;

            for (i = 0; i < self->hsize; i++)
            {
                self->speeds[i] = low + tmp * PV_POW((float)i / self->hsize, 3.0);
            }

            break;

        case 2: /* logarithmic */
            tmp = high - low;

            for (i = 0; i < self->hsize; i++)
            {
                self->speeds[i] = low + tmp * (1.0 - PV_POW(1.0 - (float)i / self->hsize, 3.0));
            }

            break;

        case 3: /* random uniform */
            tmp = high - low;

            for (i = 0; i < self->hsize; i++)
            {
                self->speeds[i] = asig_random_uniform(self->random_state ? self->random_state : &self->seed) * tmp + low;
            }

            break;

        case 4: /* random exponential min */
            for (i = 0; i < self->hsize; i++)
            {
                tmp = -PV_LOG(asig_random_uniform(self->random_state ? self->random_state : &self->seed)) * 0.05;
                tmp = tmp < 0 ? 0.0 : tmp;
                tmp = tmp > 1.0 ? 1.0 : tmp;
                self->speeds[i] = tmp * (high - low) + low;
            }

            break;

        case 5: /* random exponential max */
            for (i = 0; i < self->hsize; i++)
            {
                tmp = 1.0 - (-PV_LOG(asig_random_uniform(self->random_state ? self->random_state : &self->seed)) * 0.05);
                tmp = tmp < 0 ? 0.0 : tmp;
                tmp = tmp > 1.0 ? 1.0 : tmp;
                self->speeds[i] = tmp * (high - low) + low;
            }

            break;

        case 6: /* random bi-exponential */
            for (i = 0; i < self->hsize; i++)
            {
                tmp = asig_random_uniform(self->random_state ? self->random_state : &self->seed) * 2.0;

                if (tmp > 1.0)
                {
                    tmp = 0.5 * (-PV_LOG(2.0 - tmp) * 0.05) + 0.5;
                }
                else
                {
                    tmp = 0.5 * (PV_LOG(tmp) * 0.05) + 0.5;
                }

                tmp = tmp < 0 ? 0.0 : tmp;
                tmp = tmp > 1.0 ? 1.0 : tmp;
                self->speeds[i] = tmp * (high - low) + low;
            }

            break;

        default: /* linear */
            tmp = (high - low) / self->hsize;

            for (i = 0; i < self->hsize; i++)
            {
                self->speeds[i] = low + i * tmp;
            }

            break;
    }
}

static void kernel(asig_pv_buf_loops *self)
{
    int i, k, frame;
    asig_sample low, high, pos;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;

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
                if (self->low_stream == NULL)
                {
                    low = self->low;
                }
                else
                {
                    low = self->low_stream->data[i];
                }

                if (self->high_stream == NULL)
                {
                    high = self->high;
                }
                else
                {
                    high = self->high_stream->data[i];
                }

                if (low != self->last_low || high != self->last_high || self->mode != self->last_mode)
                {
                    self->last_low = low;
                    self->last_high = high;
                    self->last_mode = self->mode;
                    set_speeds(self, low, high);
                }

                for (k = 0; k < self->hsize; k++)
                {
                    pos = isfinite(self->pointers[k]) ? self->pointers[k] : 0;
                    frame = pv_delay_index(pos * (self->num_frames - 1), self->num_frames);
                    self->base.pv.magn[self->overcount][k] = self->magn_buf[frame][k];
                    self->base.pv.freq[self->overcount][k] = self->freq_buf[frame][k];
                    pos += self->one_on_num_frames * self->speeds[k];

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

static void select_kernel(asig_pv_buf_loops *self)
{
    self->process_kernel = kernel;
}

static asig_status prepare_failure(asig_pv_buf_loops *self, const asig_pv_stream *input, asig_status status)
{
    if (input == self->input)
    {
        self->base.pv.valid = 0;
    }

    return status;
}

asig_status asig_pv_buf_loops_prepare_input(asig_pv_buf_loops *self, const asig_pv_stream *input)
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
    self->speeds = workspace+offset;
    offset += hsize;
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
    for (int i = 0; i < hsize; i++)
    {
        self->speeds[i] = 1;
    }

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
    asig_pv_buf_loops_process(object);
}

asig_status asig_pv_buf_loops_init(
    asig_pv_buf_loops *self,
    double sample_rate,
    int frames,
    const asig_pv_stream *input,
    double length,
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

    if (!isfinite(length) || !isfinite((asig_sample)length) || length <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->length = (asig_sample)length;
    self->seed = 1;
    self->random_state = random_state;
    self->low = 1;
    self->high = 1;
    self->last_low = self->last_high = -1;
    self->last_mode = -1;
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
    status = asig_pv_buf_loops_prepare_input(self,input);
    if (status != ASIG_OK)
    {
        asig_pv_buf_loops_destroy(self);
    }

    return status;
}

asig_status asig_pv_buf_loops_init_from_server(
    asig_pv_buf_loops *self,
    const asig_server *server,
    const asig_pv_stream *input,
    double length,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_pv_buf_loops_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        length,
        random_state,
        allocator
    );
}

asig_status asig_pv_buf_loops_process(asig_pv_buf_loops *self)
{
    if (!self ||
        !asig_pv_stream_is_valid(self->input,self->base.sr,self->base.bufsize) ||
        self->size != self->input->size ||
        self->olaps != self->input->overlaps ||
        (self->low_stream && !asig_stream_is_valid(
        self->low_stream,
        self->base.bufsize
    )) || (self->high_stream && !asig_stream_is_valid(
        self->high_stream,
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

asig_status asig_pv_buf_loops_set_low(asig_pv_buf_loops *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->low = value;
    self->low_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_pv_buf_loops_set_high(asig_pv_buf_loops *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->high = value;
    self->high_stream = source;
    select_kernel(self);

    return ASIG_OK;
}

asig_status asig_pv_buf_loops_set_mode(asig_pv_buf_loops *self, int value)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->mode = value;
    select_kernel(self);

    return ASIG_OK;
}

void asig_pv_buf_loops_reset(asig_pv_buf_loops *self)
{
    memset(self->pointers,0,(size_t)self->hsize*sizeof(asig_sample));
}

void asig_pv_buf_loops_rewind(asig_pv_buf_loops *self)
{
    self->framecount = 0;
    asig_pv_buf_loops_reset(self);
}

void asig_pv_buf_loops_set_random_state(asig_pv_buf_loops *self, uint32_t *state)
{
    self->random_state = state;
}

void asig_pv_buf_loops_destroy(asig_pv_buf_loops *self)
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
