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

#include "granule.h"
#include "granular_internal.h"

#include <math.h>
#include <string.h>

/* Fixed maximum number of concurrent grain slots. */
#define MAX_GRAINS 4096

static void granule_transform_i(asig_granule *self)
{
    asig_sample dens, inc, index, amp, phase;
    int i, j, flag = 0;
    ptrdiff_t ipart;
    asig_sample pit = 0, pos = 0, dur = 0;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    dens = self->dens;

    if (dens < 0.0)
    {
        dens = 0.0;
    }

    inc = dens * self->one_on_sr;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;

        if (self->sync == 1)
        {
            /* synchronous */
            self->timer += inc;

            if (self->timer >= 1.0)
            {
                self->timer -= 1.0;
                flag = 1;
            }
        }
        else
        {
            /* asynchronous */
            if ((asig_random_next(self->random_state) * self->sr_on_rand_max) < dens)
            {
                flag = 1;
            }

        }

        /* need to start a new grain */
        if (flag)
        {
            for (j = 0; j < MAX_GRAINS; j++)
            {
                if (self->flags[j] == 0)
                {
                    self->flags[j] = 1;

                    if (j >= self->num)
                    {
                        self->num = j + 1;
                    }

                    if ((self->pitch_stream != NULL) == 0)
                    {
                        pit = self->pitch;
                    }
                    else
                    {
                        pit = self->pitch_stream->data[i];
                    }

                    if ((self->pos_stream != NULL) == 0)
                    {
                        pos = self->pos;
                    }
                    else
                    {
                        pos = self->pos_stream->data[i];
                    }

                    if ((self->dur_stream != NULL) == 0)
                    {
                        dur = self->dur;
                    }
                    else
                    {
                        dur = self->dur_stream->data[i];
                    }

                    if (pit < 0.0)
                    {
                        pit = -pit;
                    }

                    if (pos < 0.0)
                    {
                        pos = 0.0;
                    }
                    else if (pos >= size)
                    {
                        pos = (asig_sample)size;
                    }

                    if (dur < 0.0001)
                    {
                        dur = 0.0001;
                    }

                    self->gpos[j] = pos;
                    self->glen[j] = dur * self->base.sr * pit;

                    if ((pos + self->glen[j]) >= size || (pos + self->glen[j]) < 0)
                    {
                        self->flags[j] = 0;
                    }

                    self->phase[j] = 0.0;
                    self->inc[j] = 1.0 / (dur * self->base.sr);
                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (self->flags[j])
            {
                phase = self->phase[j];
                /* compute envelope */
                index = phase * envsize;
                ipart = granular_index(index);
                amp = granular_sample(envlist, (size_t)envsize, ipart) + (granular_sample(
                    envlist,
                    (size_t)envsize,
                    ipart + 1
                ) - granular_sample(
                    envlist,
                    (size_t)envsize,
                    ipart
                )) * (index - ipart);
                /* compute sampling */
                index = phase * self->glen[j] + self->gpos[j];
                ipart = granular_index(index);
                self->base.data[i] += (granular_sample(tablelist, (size_t)size, ipart) + (granular_sample(
                    tablelist,
                    (size_t)size,
                    ipart + 1
                ) - granular_sample(
                    tablelist,
                    (size_t)size,
                    ipart
                )) * (index - ipart)) * amp;
                phase += self->inc[j];

                if (phase >= 1.0)
                {
                    self->flags[j] = 0;
                }
                else
                {
                    self->phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void granule_transform_a(asig_granule *self)
{
    asig_sample index, amp, phase;
    int i, j, flag = 0;
    ptrdiff_t ipart;
    asig_sample pit = 0, pos = 0, dur = 0;

    const asig_sample *tablelist = self->table->data;
    ptrdiff_t size = self->table->size;

    const asig_sample *envlist = self->env->data;
    ptrdiff_t envsize = self->env->size;

    const asig_sample *density = self->dens_stream->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;

        if (self->sync == 1)
        {
            /* synchronous */
            self->timer += density[i] * self->one_on_sr;

            if (self->timer >= 1.0)
            {
                self->timer -= 1.0;
                flag = 1;
            }
        }
        else
        {
            /* asynchronous */
            if ((asig_random_next(self->random_state) * self->sr_on_rand_max) < density[i])
            {
                flag = 1;
            }

        }

        /* need to start a new grain */
        if (flag)
        {
            for (j = 0; j < MAX_GRAINS; j++)
            {
                if (self->flags[j] == 0)
                {
                    self->flags[j] = 1;

                    if (j >= self->num)
                    {
                        self->num = j + 1;
                    }

                    if ((self->pitch_stream != NULL) == 0)
                    {
                        pit = self->pitch;
                    }
                    else
                    {
                        pit = self->pitch_stream->data[i];
                    }

                    if ((self->pos_stream != NULL) == 0)
                    {
                        pos = self->pos;
                    }
                    else
                    {
                        pos = self->pos_stream->data[i];
                    }

                    if ((self->dur_stream != NULL) == 0)
                    {
                        dur = self->dur;
                    }
                    else
                    {
                        dur = self->dur_stream->data[i];
                    }

                    if (pit < 0.0)
                    {
                        pit = -pit;
                    }

                    if (pos < 0.0)
                    {
                        pos = 0.0;
                    }
                    else if (pos >= size)
                    {
                        pos = (asig_sample)size;
                    }

                    if (dur < 0.0001)
                    {
                        dur = 0.0001;
                    }

                    self->gpos[j] = pos;
                    self->glen[j] = dur * self->base.sr * pit;

                    if ((pos + self->glen[j]) >= size || (pos + self->glen[j]) < 0)
                    {
                        self->flags[j] = 0;
                    }

                    self->phase[j] = 0.0;
                    self->inc[j] = 1.0 / (dur * self->base.sr);
                    break;
                }
            }
        }

        /* compute active grains */
        for (j = 0; j < self->num; j++)
        {
            if (self->flags[j])
            {
                phase = self->phase[j];
                // compute envelope
                index = phase * envsize;
                ipart = granular_index(index);
                amp = granular_sample(envlist, (size_t)envsize, ipart) + (granular_sample(
                    envlist,
                    (size_t)envsize,
                    ipart + 1
                ) - granular_sample(
                    envlist,
                    (size_t)envsize,
                    ipart
                )) * (index - ipart);
                // compute sampling
                index = phase * self->glen[j] + self->gpos[j];
                ipart = granular_index(index);
                self->base.data[i] += (granular_sample(tablelist, (size_t)size, ipart) + (granular_sample(
                    tablelist,
                    (size_t)size,
                    ipart + 1
                ) - granular_sample(
                    tablelist,
                    (size_t)size,
                    ipart
                )) * (index - ipart)) * amp;
                phase += self->inc[j];

                if (phase >= 1.0)
                {
                    self->flags[j] = 0;
                }
                else
                {
                    self->phase[j] = phase;
                }

            }
        }

        flag = 0;
    }
}

static void granule_select_mode(asig_granule *self)
{
    int procmode;
    procmode = (self->dens_stream != NULL);

    switch (procmode)
    {
        case 0:
            self->process = granule_transform_i;
            break;

        case 1:
            self->process = granule_transform_a;
            break;
    }

}

static void process_callback(void *object)
{
    asig_granule_process(object);
}

asig_status asig_granule_init(
    asig_granule *self,
    double sample_rate,
    int frames,
    const asig_table *table,
    const asig_table *env,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) ||
        !granular_table_valid(table) ||
        !granular_table_valid(env) ||
        !random_state)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->timer = 1.0;
    self->num = 0;
    self->sync = 1;
    self->one_on_sr = 1.0 / self->base.sr;
    self->sr_on_rand_max = self->base.sr / (asig_sample)UINT32_MAX;
    self->dens = 50;
    self->pitch = 1;
    self->pos = 0.0;
    self->dur = 0.1;
    self->table = table;
    self->env = env;
    self->random_state = random_state;
    self->storage = selected.alloc(selected.context, (size_t)MAX_GRAINS * 4 * sizeof(asig_sample));
    self->integer_storage = selected.alloc(selected.context, (size_t)MAX_GRAINS * 1 * sizeof(int));
    if (!self->storage || !self->integer_storage)
    {
        asig_granule_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->storage, 0, (size_t)MAX_GRAINS * 4 * sizeof(asig_sample));
    memset(self->integer_storage, 0, (size_t)MAX_GRAINS * 1 * sizeof(int));
    self->gpos = self->storage + (size_t)MAX_GRAINS * 0;
    self->glen = self->storage + (size_t)MAX_GRAINS * 1;
    self->inc = self->storage + (size_t)MAX_GRAINS * 2;
    self->phase = self->storage + (size_t)MAX_GRAINS * 3;
    self->flags = self->integer_storage + (size_t)MAX_GRAINS * 0;
    granule_select_mode(self);

    return ASIG_OK;
}

asig_status asig_granule_init_from_server(
    asig_granule *self,
    const asig_server *server,
    const asig_table *table,
    const asig_table *env,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_granule_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        table,
        env,
        random_state,
        allocator
    );
}

void asig_granule_destroy(asig_granule *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    if (self->integer_storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->integer_storage);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_granule_process(asig_granule *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_granule_set_table(asig_granule *self, const asig_table *table)
{
    if (!self || !self->base.data || !granular_table_valid(table))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->table = table;

    return ASIG_OK;
}

asig_status asig_granule_set_env(asig_granule *self, const asig_table *env)
{
    if (!self || !self->base.data || !granular_table_valid(env))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->env = env;

    return ASIG_OK;
}

asig_status asig_granule_set_dens(asig_granule *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dens = value;
    self->dens_stream = source;
    granule_select_mode(self);

    return ASIG_OK;
}

asig_status asig_granule_set_pitch(asig_granule *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pitch = value;
    self->pitch_stream = source;
    granule_select_mode(self);

    return ASIG_OK;
}

asig_status asig_granule_set_pos(asig_granule *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->pos = value;
    self->pos_stream = source;
    granule_select_mode(self);

    return ASIG_OK;
}

asig_status asig_granule_set_dur(asig_granule *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->dur = value;
    self->dur_stream = source;
    granule_select_mode(self);

    return ASIG_OK;
}

void asig_granule_set_sync(asig_granule *self, int sync)
{
    self->sync = sync > 0;
}
