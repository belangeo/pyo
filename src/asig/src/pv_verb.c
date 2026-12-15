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

#include "pv_verb.h"

#include <string.h>

static void verb_ii(asig_pv_verb *self)
{
    int i, k;
    asig_sample revtime, damp, mag, amp, fre;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    revtime = self->revtime;
    damp = self->damp;

    if (revtime < 0.0)
    {
        revtime = 0.0;
    }
    else if (revtime > 1.0)
    {
        revtime = 1.0;
    }

    revtime = (asig_sample)(revtime * 0.25 + 0.75);

    if (damp < 0.0)
    {
        damp = 0.0;
    }
    else if (damp > 1.0)
    {
        damp = 1.0;
    }

    damp = (asig_sample)(damp * 0.003 + 0.997);

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->base.pv.size - 1))
        {
            amp = 1.0;

            for (k = 0; k < (self->base.pv.size / 2); k++)
            {
                mag = magn[self->overcount][k];
                fre = freq[self->overcount][k];

                if (mag > self->l_magn[k])
                {
                    self->base.pv.magn[self->overcount][k] = self->l_magn[k] = mag;
                    self->base.pv.freq[self->overcount][k] = self->l_freq[k] = fre;
                }
                else
                {
                    self->base.pv.magn[self->overcount][k] = self->l_magn[k] =
                        mag + (self->l_magn[k] - mag) * revtime * amp;
                    self->base.pv.freq[self->overcount][k] = self->l_freq[k] =
                        fre + (self->l_freq[k] - fre) * revtime * amp;
                }

                amp *= damp;
            }

            self->overcount++;

            if (self->overcount >= self->base.pv.overlaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void verb_ai(asig_pv_verb *self)
{
    int i, k;
    asig_sample revtime, damp, mag, amp, fre;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *rvt = self->revtime_stream->data;
    damp = self->damp;

    if (damp < 0.0)
    {
        damp = 0.0;
    }
    else if (damp > 1.0)
    {
        damp = 1.0;
    }

    damp = (asig_sample)(damp * 0.003 + 0.997);

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->base.pv.size - 1))
        {
            revtime = rvt[i];

            if (revtime < 0.0)
            {
                revtime = 0.0;
            }
            else if (revtime > 1.0)
            {
                revtime = 1.0;
            }

            revtime = (asig_sample)(revtime * 0.25 + 0.75);
            amp = 1.0;

            for (k = 0; k < (self->base.pv.size / 2); k++)
            {
                mag = magn[self->overcount][k];
                fre = freq[self->overcount][k];

                if (mag > self->l_magn[k])
                {
                    self->base.pv.magn[self->overcount][k] = self->l_magn[k] = mag;
                    self->base.pv.freq[self->overcount][k] = self->l_freq[k] = fre;
                }
                else
                {
                    self->base.pv.magn[self->overcount][k] = self->l_magn[k] =
                        mag + (self->l_magn[k] - mag) * revtime * amp;
                    self->base.pv.freq[self->overcount][k] = self->l_freq[k] =
                        fre + (self->l_freq[k] - fre) * revtime * amp;
                }

                amp *= damp;
            }

            self->overcount++;

            if (self->overcount >= self->base.pv.overlaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void verb_ia(asig_pv_verb *self)
{
    int i, k;
    asig_sample revtime, damp, mag, amp, fre;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    revtime = self->revtime;
    asig_sample *dmp = self->damp_stream->data;

    if (revtime < 0.0)
    {
        revtime = 0.0;
    }
    else if (revtime > 1.0)
    {
        revtime = 1.0;
    }

    revtime = (asig_sample)(revtime * 0.25 + 0.75);

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->base.pv.size - 1))
        {
            damp = dmp[i];

            if (damp < 0.0)
            {
                damp = 0.0;
            }
            else if (damp > 1.0)
            {
                damp = 1.0;
            }

            damp = (asig_sample)(damp * 0.003 + 0.997);
            amp = 1.0;

            for (k = 0; k < (self->base.pv.size / 2); k++)
            {
                mag = magn[self->overcount][k];
                fre = freq[self->overcount][k];

                if (mag > self->l_magn[k])
                {
                    self->base.pv.magn[self->overcount][k] = self->l_magn[k] = mag;
                    self->base.pv.freq[self->overcount][k] = self->l_freq[k] = fre;
                }
                else
                {
                    self->base.pv.magn[self->overcount][k] = self->l_magn[k] =
                        mag + (self->l_magn[k] - mag) * revtime * amp;
                    self->base.pv.freq[self->overcount][k] = self->l_freq[k] =
                        fre + (self->l_freq[k] - fre) * revtime * amp;
                }

                amp *= damp;
            }

            self->overcount++;

            if (self->overcount >= self->base.pv.overlaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void verb_aa(asig_pv_verb *self)
{
    int i, k;
    asig_sample revtime, damp, mag, amp, fre;
    asig_sample **magn = self->input->magn;
    asig_sample **freq = self->input->freq;
    int *count = self->input->count;
    asig_sample *rvt = self->revtime_stream->data;
    asig_sample *dmp = self->damp_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.pv.count[i] = count[i];

        if (count[i] >= (self->base.pv.size - 1))
        {
            revtime = rvt[i];

            if (revtime < 0.0)
            {
                revtime = 0.0;
            }
            else if (revtime > 1.0)
            {
                revtime = 1.0;
            }

            revtime = (asig_sample)(revtime * 0.25 + 0.75);
            damp = dmp[i];

            if (damp < 0.0)
            {
                damp = 0.0;
            }
            else if (damp > 1.0)
            {
                damp = 1.0;
            }

            damp = (asig_sample)(damp * 0.003 + 0.997);
            amp = 1.0;

            for (k = 0; k < (self->base.pv.size / 2); k++)
            {
                mag = magn[self->overcount][k];
                fre = freq[self->overcount][k];

                if (mag > self->l_magn[k])
                {
                    self->base.pv.magn[self->overcount][k] = self->l_magn[k] = mag;
                    self->base.pv.freq[self->overcount][k] = self->l_freq[k] = fre;
                }
                else
                {
                    self->base.pv.magn[self->overcount][k] = self->l_magn[k] =
                        mag + (self->l_magn[k] - mag) * revtime * amp;
                    self->base.pv.freq[self->overcount][k] = self->l_freq[k] =
                        fre + (self->l_freq[k] - fre) * revtime * amp;
                }

                amp *= damp;
            }

            self->overcount++;

            if (self->overcount >= self->base.pv.overlaps)
            {
                self->overcount = 0;
            }
        }
    }
}

static void verb_dispatch(asig_pv_verb *self)
{
    self->process_kernel = self->revtime_stream ? (self->damp_stream ? verb_aa : verb_ai) :
        (self->damp_stream ? verb_ia : verb_ii);
}

static void verb_callback(void *object)
{
    asig_pv_verb_process(object);
}

/* A failed update of the current source invalidates this block without discarding prepared storage. */
static asig_status verb_prepare_failure(asig_pv_verb *self, const asig_pv_stream *input, asig_status status)
{
    if (self && self->input == input)
    {
        self->base.pv.valid = 0;
    }

    return status;
}

asig_status asig_pv_verb_prepare_input(asig_pv_verb *self, const asig_pv_stream *input)
{
    if (!self || !asig_pv_stream_is_valid(input, self->base.sr, self->base.bufsize))
    {
        return verb_prepare_failure(self, input, ASIG_INVALID_ARGUMENT);
    }

    if (self->history && self->base.pv.size == input->size && self->base.pv.overlaps == input->overlaps)
    {
        self->input = input;
        return ASIG_OK;
    }

    asig_sample *history = self->base.allocator.alloc(
        self->base.allocator.context,
        (size_t)input->size * sizeof(*history)
    );
    if (!history)
    {
        return verb_prepare_failure(self, input, ASIG_OUT_OF_MEMORY);
    }

    memset(history, 0, (size_t)input->size * sizeof(*history));

    asig_status status = asig_pv_object_resize(&self->base, input->size, input->overlaps);
    if (status != ASIG_OK)
    {
        self->base.allocator.free(self->base.allocator.context, history);
        return verb_prepare_failure(self, input, status);
    }

    if (self->history)
    {
        self->base.allocator.free(self->base.allocator.context, self->history);
    }

    self->history = self->l_magn = history;
    self->l_freq = history + input->size / 2;
    self->overcount = 0;
    self->input = input;

    return ASIG_OK;
}

asig_status asig_pv_verb_init(
    asig_pv_verb *self,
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
    memset(self, 0, sizeof(*self));
    if (!asig_pv_stream_is_valid(input, sample_rate, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_pv_object_init(
        &self->base,
        sample_rate,
        frames,
        input->size,
        input->overlaps,
        &selected,
        verb_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->revtime = self->damp = (asig_sample).75;
    verb_dispatch(self);

    status = asig_pv_verb_prepare_input(self, input);
    if (status != ASIG_OK)
    {
        asig_pv_verb_destroy(self);
    }

    return status;
}

asig_status asig_pv_verb_init_from_server(
    asig_pv_verb *self,
    const asig_server *server,
    const asig_pv_stream *input,
    const asig_allocator *allocator
)
{
    return asig_pv_verb_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        allocator
    );
}

asig_status asig_pv_verb_process(asig_pv_verb *self)
{
    if (!self || !self->history || !asig_pv_stream_is_valid(self->input, self->base.sr, self->base.bufsize) ||
        self->base.pv.size != self->input->size || self->base.pv.overlaps != self->input->overlaps)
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

void asig_pv_verb_set_revtime(asig_pv_verb *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return;
    }

    self->revtime = (asig_sample)value;
    self->revtime_stream = source;
    verb_dispatch(self);
}

void asig_pv_verb_set_damp(asig_pv_verb *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return;
    }

    self->damp = (asig_sample)value;
    self->damp_stream = source;
    verb_dispatch(self);
}

void asig_pv_verb_destroy(asig_pv_verb *self)
{
    if (!self)
    {
        return;
    }

    if (self->history)
    {
        self->base.allocator.free(self->base.allocator.context, self->history);
    }

    asig_pv_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
