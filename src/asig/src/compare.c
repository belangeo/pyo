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

#include "compare.h"
#include "utils_internal.h"

static asig_sample predicate_lt(asig_sample in, asig_sample comp)
{
    if (in < comp)
    {
        return 1.0;
    }
    else
    {
        return 0.0;
    }
}

static asig_sample predicate_elt(asig_sample in, asig_sample comp)
{
    if (in <= comp)
    {
        return 1.0;
    }
    else
    {
        return 0.0;
    }
}

static asig_sample predicate_gt(asig_sample in, asig_sample comp)
{
    if (in > comp)
    {
        return 1.0;
    }
    else
    {
        return 0.0;
    }
}

static asig_sample predicate_egt(asig_sample in, asig_sample comp)
{
    if (in >= comp)
    {
        return 1.0;
    }
    else
    {
        return 0.0;
    }
}

static asig_sample predicate_eq(asig_sample in, asig_sample comp)
{
    if (in >= (comp - 0.0001) && in <= (comp + 0.0001))
    {
        return 1.0;
    }
    else
    {
        return 0.0;
    }
}

static asig_sample predicate_neq(asig_sample in, asig_sample comp)
{
    if (in <= (comp - 0.0001) || in >= (comp + 0.0001))
    {
        return 1.0;
    }
    else
    {
        return 0.0;
    }
}

/* Render Compare using the selected numerical control mode. */
static void kernel_process_i(asig_compare *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    asig_sample comp = self->comp;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = (*self->compare_func_ptr)(in[i], comp);
    }
}

/* Render Compare using the selected numerical control mode. */
static void kernel_process_a(asig_compare *self)
{
    int i;
    const asig_sample *in = self->input_stream->data;
    const asig_sample *comp = self->comp_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = (*self->compare_func_ptr)(in[i], comp[i]);
    }
}

/* Cache dispatch after a control or connection changes. */
static void select_process(asig_compare *self)
{
    if (self->comp_stream == NULL)
    {
        self->process = kernel_process_i;
    }
    else if (self->comp_stream != NULL)
    {
        self->process = kernel_process_a;
    }
}

/* Native scheduler owner; no Python state enters the numerical object. */
static void process_callback(void *object)
{
    asig_compare_process(object);
}

asig_status asig_compare_init(asig_compare *self, double sample_rate, int frames, const asig_allocator *allocator)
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

    self->compare_func_ptr = predicate_lt;
    self->comp = 0;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_compare_init_from_server(
    asig_compare *self,
    const asig_server *server,
    const asig_allocator *allocator
)
{
    return asig_compare_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        allocator
    );
}

void asig_compare_process(asig_compare *self)
{
    if (!self->input_stream)
    {
        memset(self->base.data, 0, (size_t)self->base.bufsize * sizeof(asig_sample));
        return;
    }

    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_compare_destroy(asig_compare *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_compare_set_input(asig_compare *self, double value, const asig_stream *source)
{
    (void)value;
    if (!self || !asig_stream_is_valid(source, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_compare_set_comp(asig_compare *self, double value, const asig_stream *source)
{
    if (!self || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->comp = value;
    self->comp_stream = source;
    select_process(self);

    return ASIG_OK;
}

asig_status asig_compare_set_mode(asig_compare *self, int mode)
{
    if (!self || mode < 0 || mode > 5)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Comparison IDs match the public operator ordering. */
    static asig_sample (*const predicates[])(asig_sample, asig_sample) = {predicate_lt, predicate_elt, predicate_gt, predicate_egt, predicate_eq, predicate_neq};
    self->compare_func_ptr = predicates[mode];
    self->mode = mode;
    select_process(self);

    return ASIG_OK;
}
