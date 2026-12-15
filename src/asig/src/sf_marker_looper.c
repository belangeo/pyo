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

#include "sf_marker_looper.h"
#include "sf_marker_internal.h"

/* Prepare a following interval while preserving the original lookahead order. */
static void choose_mark(asig_sf_marker_looper *self, int dir);

static void choose_mark(asig_sf_marker_looper *self, int dir)
{
    int mark;

    double selected = self->mark_stream ? self->mark_stream->data[0] : self->mark;
    mark = !isfinite(selected) || selected < INT_MIN || selected > INT_MAX ? -1 : (int)selected;

    if (mark < 0 || mark >= self->markers_size)
    {
        mark = self->markers_size / 2;
    }

    self->old_mark = mark;

    if (dir == 1)
    {
        if (self->start_pos == -1)
        {
            self->start_pos = self->markers[mark];
            self->end_pos = self->markers[mark + 1];
        }
        else
        {
            self->start_pos = self->next_start_pos;
            self->end_pos = self->next_end_pos;
        }

        self->next_start_pos = self->markers[mark];
        self->next_end_pos = self->markers[mark + 1];
    }
    else
    {
        mark = self->markers_size - mark;

        if (self->start_pos == -1)
        {
            self->start_pos = self->markers[mark];
            self->end_pos = self->markers[mark - 1];
        }
        else
        {
            self->start_pos = self->next_start_pos;
            self->end_pos = self->next_end_pos;
        }

        self->next_start_pos = self->markers[mark];
        self->next_end_pos = self->markers[mark - 1];
    }
}

static void read_frames(asig_sf_marker_looper *self)
{
    asig_sample sp, frac, bufpos, delta, tmp;
    int i, j, shortbuflen;
    int64_t totlen, buflen, bufindex;
    int64_t index;

    sp = self->speed_stream ? self->speed_stream->data[0] : (asig_sample)self->speed;

    delta = MARKER_FABS(sp) * self->sr_scale;

    buflen = (int64_t)(self->base.bufsize *delta + 0.5) + 64;
    totlen = self->snd_chnls *buflen;
    asig_sample *buffer = self->buffer;

    if (sp > 0)   /*reading forward */
    {
        if (self->last_dir == 0 && self->next_start_pos > self->next_end_pos)
        {
            tmp = self->next_start_pos;
            self->next_start_pos = self->next_end_pos;
            self->next_end_pos = tmp;
        }

        if (self->start_pos == -1 || self->last_dir == 0)
        {
            self->last_dir = 1;
            choose_mark(self, 1);
            self->pointer_pos = self->start_pos;
        }

        if (self->last_dir != 1)
        {
            tmp = self->start_pos;
            self->start_pos = self->end_pos;
            self->end_pos = tmp;
            if (self->next_start_pos > self->next_end_pos)
            {
                tmp = self->next_start_pos;
                self->next_start_pos = self->next_end_pos;
                self->next_end_pos = tmp;
            }

            self->last_dir = 1;
        }

        index = (int64_t)self->pointer_pos;
        if ((self->last_status = marker_seek(&self->file, index, &self->read_position)) != ASIG_OK)
        {
            return;
        } /*sets position pointer in the file */

        /* fill a buffer with enough samples to satisfy speed reading */
        /* if not enough samples to read in the file */
        if ((index + buflen) > self->end_pos)
        {
            shortbuflen = self->end_pos - index;
            if ((self->last_status = marker_read(
                &self->file,
                &self->read_position,
                buffer,
                shortbuflen * self->snd_chnls
            )) != ASIG_OK)
            {
                return;
            }

            /* wrap around and read new samples if loop */
            int pad = buflen - shortbuflen;
            int padlen = pad * self->snd_chnls;
            asig_sample *buftemp = self->temporary;
            if ((self->last_status = marker_seek(
                &self->file,
                (int64_t)self->next_start_pos,
                &self->read_position
            )) != ASIG_OK)
            {
                return;
            }

            if ((self->last_status = marker_read(&self->file,&self->read_position, buftemp, padlen)) != ASIG_OK)
            {
                return;
            }

            for (i = 0; i < (padlen); i++)
            {
                buffer[i + shortbuflen * self->snd_chnls] = buftemp[i];
            }
        }
        else
        {
            /* without zero padding */
            if ((self->last_status = marker_read(&self->file,&self->read_position, buffer, totlen)) != ASIG_OK)
            {
                return;
            }
        }

        /* de-interleave samples */
        for (i = 0; i < totlen; i++)
        {
            self->planar[(size_t)(i % self->snd_chnls)*(buflen+1)+((int64_t)(i / self->snd_chnls))] = buffer[i];
        }

        /* fill data with samples */
        for (i = 0; i < self->base.bufsize; i++)
        {
            bufpos = self->pointer_pos - index;
            bufindex = (int64_t)bufpos;
            frac = bufpos - bufindex;

            for (j = 0; j < self->snd_chnls; j++)
            {
                self->base.samples[i + (j * self->base.bufsize)] = self->interpolate(
                    (self->planar+(size_t)(j)*(buflen+1)),
                    bufindex,
                    frac,
                    buflen
                );
            }

            self->pointer_pos += delta;
        }

        if (self->pointer_pos >= self->end_pos)
        {
            asig_sample off = self->pointer_pos - self->end_pos;
            choose_mark(self, 1);
            asig_sample length = self->end_pos-self->start_pos;
            if (off > length)
            {
                off = (asig_sample)fmod(off,length);
            }

            self->pointer_pos = self->start_pos + off;
        }
    }
    else if (sp < 0)   /*reading backward */
    {
        if (self->start_pos == -1 || self->last_dir != -1)
        {
            self->last_dir = self->start_pos = -1;
            choose_mark(self, 0);
            self->pointer_pos = self->start_pos;
        }

        index = (int64_t)self->pointer_pos + 1;

        /* fill a buffer with enough samples to satisfy speed reading */
        /* if not enough samples to read in the file */
        if ((index - buflen) < self->end_pos)
        {
            shortbuflen = index - self->end_pos;
            int pad = buflen - shortbuflen;
            int padlen = pad * self->snd_chnls;

            /* wrap around and read new samples if loop */
            asig_sample *buftemp = self->temporary;
            if ((self->last_status = marker_seek(
                &self->file,
                (int64_t)self->next_start_pos - pad,
                &self->read_position
            )) != ASIG_OK)
            {
                return;
            }

            if ((self->last_status = marker_read(&self->file,&self->read_position, buftemp, padlen)) != ASIG_OK)
            {
                return;
            }

            for (i = 0; i < padlen; i++)
            {
                buffer[i] = buftemp[i];
            }

            asig_sample *buftemp2 = self->temporary;
            if ((self->last_status = marker_seek(&self->file, (int64_t)self->end_pos, &self->read_position)) != ASIG_OK)
            {
                return;
            } /*sets position pointer in the file */
            if ((self->last_status = marker_read(
                &self->file,
                &self->read_position,
                buftemp2,
                shortbuflen * self->snd_chnls
            )) != ASIG_OK)
            {
                return;
            }

            for (i = 0; i < (shortbuflen * self->snd_chnls); i++)
            {
                buffer[i + padlen] = buftemp2[i];
            }
        }
        else
        {
            /* without zero padding */
            if ((self->last_status = marker_seek(&self->file, index - buflen, &self->read_position)) != ASIG_OK)
            {
                return;
            } /*sets position pointer in the file */
            if ((self->last_status = marker_read(&self->file,&self->read_position, buffer, totlen)) != ASIG_OK)
            {
                return;
            }
        }

        /* de-interleave samples */
        for (i = 0; i < totlen; i++)
        {
            self->planar[(size_t)(i % self->snd_chnls)*(buflen+1)+((int64_t)(i / self->snd_chnls))] = buffer[i];
        }

        /* reverse arrays */
        asig_sample swap;

        for (i = 0; i < self->snd_chnls; i++)
        {
            int a;
            int b = buflen;

            for (a = 0; a < --b; a++)
            {
                swap = self->planar[(size_t)(i)*(buflen+1)+(a)];
                self->planar[(size_t)(i)*(buflen+1)+(a)] = self->planar[(size_t)(i)*(buflen+1)+(b)];
                self->planar[(size_t)(i)*(buflen+1)+(b)] = swap;
            }
        }

        /* fill stream buffer with samples */
        for (i = 0; i < self->base.bufsize; i++)
        {
            bufpos = index - self->pointer_pos;
            bufindex = (int64_t)bufpos;
            frac = bufpos - bufindex;

            for (j = 0; j < self->snd_chnls; j++)
            {
                self->base.samples[i + (j * self->base.bufsize)] = self->interpolate(
                    (self->planar+(size_t)(j)*(buflen+1)),
                    bufindex,
                    frac,
                    buflen
                );
            }

            self->pointer_pos -= delta;
        }

        if (self->pointer_pos <= self->end_pos)
        {
            asig_sample off = self->end_pos - self->pointer_pos;
            choose_mark(self, 0);
            asig_sample length = self->start_pos-self->end_pos;
            if (off > length)
            {
                off = (asig_sample)fmod(off,length);
            }

            self->pointer_pos = self->start_pos - off;
        }
    }
    else
    {
        /* speed == 0 */
        self->last_dir = 0;

        for (i = 0; i < (self->base.bufsize * self->snd_chnls); i++)
        {
            self->base.samples[i] = 0.0;
        }
    }
}

/* Workspace preparation is separate from rendering and commits only after allocation succeeds. */
static asig_status ensure_workspace(asig_sf_marker_looper *self, asig_sample speed)
{
    int64_t needed = 0;
    asig_status status = marker_length(self->base.bufsize,self->snd_chnls,speed,self->sr_scale,&needed);
    if (status != ASIG_OK || needed <= self->capacity)
    {
        return status;
    }

    size_t plane = ((size_t)needed+1)*self->snd_chnls;
    asig_sample *prepared = self->base.allocator.alloc(self->base.allocator.context,3*plane*sizeof(*prepared));
    if (!prepared)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    self->base.allocator.free(self->base.allocator.context,self->workspace);
    self->workspace = prepared;
    self->buffer = prepared;
    self->planar = prepared+plane;
    self->temporary = prepared+2*plane;
    self->capacity = needed;

    return ASIG_OK;
}

asig_status asig_sf_marker_looper_prepare(asig_sf_marker_looper *self)
{
    asig_sample speed = self->speed_stream ? self->speed_stream->data[0] : (asig_sample)self->speed;

    return self->last_status = ensure_workspace(self,speed);
}

asig_status asig_sf_marker_looper_process(asig_sf_marker_looper *self)
{
    asig_sample speed = self->speed_stream ? self->speed_stream->data[0] : (asig_sample)self->speed;
    int64_t needed = 0;
    self->last_status = marker_length(self->base.bufsize,self->snd_chnls,speed,self->sr_scale,&needed);
    if (self->last_status == ASIG_OK && needed > self->capacity)
    {
        self->last_status = ASIG_INVALID_ARGUMENT;
    }

    if (self->last_status == ASIG_OK)
    {
        read_frames(self);
    }

    if (self->last_status != ASIG_OK)
    {
        memset(self->base.samples,0,(size_t)self->base.bufsize*self->base.output_count*sizeof(asig_sample));
    }

    return self->last_status;
}

static void process_callback(void *object)
{
    asig_sf_marker_looper_process(object);
}

asig_status asig_sf_marker_looper_init(
    asig_sf_marker_looper *self,
    double sample_rate,
    int frames,
    const char *path,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self,0,sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_sample_rate_is_valid(sample_rate) || frames < 1 || !path)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_soundfile_info info = {0};
    asig_status status = asig_soundfile_open(&self->file,path,ASIG_SOUNDFILE_READ,&info,&selected);
    if (status != ASIG_OK)
    {
        return status;
    }

    if (!info.seekable ||
        info.frames < 1 ||
        info.frames > INT64_C(9007199254740991) ||
        info.channels < 1 ||
        info.channels > INT_MAX/frames)
    {
        status = ASIG_INVALID_ARGUMENT;
        goto fail;
    }

    status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)info.channels,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        goto fail;
    }

    self->snd_size = info.frames;
    self->snd_chnls = info.channels;
    self->snd_sr = info.sample_rate;
    self->sr_scale = self->snd_sr/self->base.sr;
    self->speed = 1;
    self->start_pos = self->end_pos = -1;
    self->last_dir = 1;
    self->interp = 2;
    self->interpolate = asig_interpolation_select(2);
    self->old_mark = -1;
    status = marker_import(&self->file,&selected,&self->markers,&self->markers_size);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    status = asig_sf_marker_looper_prepare(self);
    if (status != ASIG_OK)
    {
        goto fail;
    }

    return ASIG_OK;
fail:
    asig_sf_marker_looper_destroy(self);

    return status;
}

asig_status asig_sf_marker_looper_init_from_server(
    asig_sf_marker_looper *self,
    const asig_server *server,
    const char *path,
    const asig_allocator *allocator
)
{
    return asig_sf_marker_looper_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size( server ) : 0,
        path,
        allocator
    );
}

asig_status asig_sf_marker_looper_set_speed(asig_sf_marker_looper *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || !isfinite((asig_sample)value) || (source && !asig_stream_is_valid(
        source,
        self->base.bufsize
    )))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!source)
    {
        asig_status status = ensure_workspace(self,(asig_sample)value);
        if (status != ASIG_OK)
        {
            return status;
        }
    }

    self->speed = value;
    self->speed_stream = source;

    return ASIG_OK;
}

asig_status asig_sf_marker_looper_set_interp(asig_sf_marker_looper *self, int mode)
{
    asig_interpolation_fn interpolate = asig_interpolation_select(mode);
    if (!self || !interpolate)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->interp = mode == 0 ? 2 : mode;
    self->interpolate = interpolate;

    return ASIG_OK;
}

void asig_sf_marker_looper_destroy(asig_sf_marker_looper *self)
{
    if (!self)
    {
        return;
    }

    asig_soundfile_close(&self->file);
    if (self->markers)
    {
        self->base.allocator.free(self->base.allocator.context,self->markers);
    }

    if (self->workspace)
    {
        self->base.allocator.free(self->base.allocator.context,self->workspace);
    }

    asig_multi_output_destroy(&self->base);
    memset(self,0,sizeof(*self));
}

asig_status asig_sf_marker_looper_set_mark(asig_sf_marker_looper *self, double value, const asig_stream *source)
{
    if (!self || !isfinite(value) || (source && !asig_stream_is_valid(source,self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->mark = value;
    self->mark_stream = source;

    return ASIG_OK;
}
