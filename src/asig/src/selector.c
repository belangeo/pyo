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

#include "selector.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Precision-selected original gain functions and angular constants. */
#ifdef ASIG_USE_DOUBLE
#define PAN_SQRT sqrt
#define PAN_SIN sin
#define PAN_COS cos
#define PAN_POW pow
#else
#define PAN_SQRT sqrtf
#define PAN_SIN sinf
#define PAN_COS cosf
#define PAN_POW powf
#endif // ASIG_USE_DOUBLE

/* Original angular constants, evaluated at the original conversion points. */
#define PAN_PI 3.1415926535897932384626433832795
#define PAN_TWO_PI 6.283185307179586476925286766559

static asig_sample clip(asig_sample value)
{
    if (!isfinite(value) || value < 0)
    {
        return 0;
    }
    else if (value > 1)
    {
        return 1;
    }

    return value;
}

static asig_sample select_sample(asig_selector *self, asig_sample voice, int sample)
{
    if (isnan(voice) || voice < 0)
    {
        voice = 0;
    }
    else if (voice > (asig_sample)(self->source_count - 1))
    {
        voice = (asig_sample)(self->source_count - 1);
    }

    size_t first = (size_t)voice;
    if (first >= self->source_count - 1)
    {
        first = self->source_count - 2;
    }

    voice = clip(voice - first);
    asig_sample left = self->sources[first]->data[sample];
    asig_sample right = self->sources[first + 1]->data[sample];
    if (self->mode == 0)
    {
        return left * PAN_SQRT(1.0 - voice) + right * PAN_SQRT(voice);
    }

    return left * (1.0 - voice) + right * voice;
}

static void process_scalar(asig_selector *self)
{
    asig_sample voice = self->voice;
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = select_sample(self, voice, i);
    }
}

static void process_audio(asig_selector *self)
{
    for (int i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = select_sample(self, self->voice_source->data[i], i);
    }
}

static void process_callback(void *object)
{
    asig_selector_process(object);
}

asig_status asig_selector_set_sources(asig_selector *self, const asig_stream *const *sources, size_t count)
{
    if (!self || !self->base.data || count > INT_MAX || count > SIZE_MAX / sizeof(*sources) ||
        (count && !sources) || count < 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        if (!asig_stream_is_valid(sources[i], self->base.bufsize))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    const asig_stream **replacement = NULL;
    if (count)
    {
        replacement = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*replacement));
        if (!replacement)
        {
            return ASIG_OUT_OF_MEMORY;
        }

        memcpy(replacement, sources, count * sizeof(*replacement));
    }

    self->base.allocator.free(self->base.allocator.context, self->sources);
    self->sources = replacement;
    self->source_count = count;

    return ASIG_OK;
}

asig_status asig_selector_init(
    asig_selector *self,
    double sample_rate,
    int frames,
    const asig_stream *const *sources,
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
    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    status = asig_selector_set_sources(self, sources, count);
    if (status != ASIG_OK)
    {
        asig_selector_destroy(self);
        return status;
    }

    self->process = process_scalar;

    return ASIG_OK;
}

asig_status asig_selector_init_from_server(
    asig_selector *self,
    const asig_server *server,
    const asig_stream *const *sources,
    size_t count,
    const asig_allocator *allocator
)
{
    return asig_selector_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        sources,
        count,
        allocator
    );
}

void asig_selector_process(asig_selector *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_selector_set_voice(asig_selector *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->voice = value;
    self->voice_source = source;
    self->process = source ? process_audio : process_scalar;

    return ASIG_OK;
}

void asig_selector_set_mode(asig_selector *self, int mode)
{
    self->mode = mode;
}

void asig_selector_destroy(asig_selector *self)
{
    if (!self)
    {
        return;
    }

    if (self->sources)
    {
        self->base.allocator.free(self->base.allocator.context, self->sources);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}
