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

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>

#include "asig.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* Allocator fault injection, outstanding storage and callback allocation accounting. */
typedef struct
{
    int remaining;
    int live;
    int calls;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *memory = malloc(bytes);
    if (memory)
    {
        state->live++;
    }

    return memory;
}

static void release(void *context, void *memory)
{
    allocation_state *state = context;
    if (memory)
    {
        state->live--;
        free(memory);
    }
}

static void *resize(void *context, void *memory, size_t bytes)
{
    (void)context;

    return realloc(memory, bytes);
}

/* Current numerical comparison case, printed only on failure. */
static const char *test_name;
static int test_mode, test_loop, test_shape, test_interp, test_block;

static void test_granulator_failures(void)
{
    asig_sample data[129] = {0};
    asig_table table, env, invalid;
    asig_table_init(&table, data, 128, 8000);
    asig_table_init(&env, data, 128, 8000);
    memset(&invalid, 0, sizeof(invalid));
    double rate = 8000;
    int frames = 17;
    uint32_t seed = 123;
    for (int fail = 0; fail < 8; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_granulator self;
        asig_status status = asig_granulator_init(&self, rate, frames, &table, &env, 4, .015, &seed, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            const asig_table *previous = self.table;
            assert(asig_granulator_set_table(&self, &invalid) == ASIG_INVALID_ARGUMENT);
            assert(self.table == previous);
            asig_sample short_data[1] = {0};
            asig_stream short_stream;
            asig_stream_init(&short_stream, 1, short_data, NULL, NULL);
            assert(asig_granulator_set_pitch(&self, 2, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(self.pitch == 1);
            asig_sample *storage = self.storage;
            uint32_t word = seed;
            state.remaining = 0;
            assert(asig_granulator_set_grains(&self, 512) == ASIG_OUT_OF_MEMORY);
            assert(self.storage == storage && self.ngrains == 4 && seed == word);
            assert(asig_granulator_set_basedur(&self, 0) == ASIG_INVALID_ARGUMENT);
            assert(asig_granulator_set_basedur(&self, INFINITY) == ASIG_INVALID_ARGUMENT);
            table.size = env.size = 1;
            asig_granulator_process(&self);
            table.size = env.size = 128;
        }

        asig_granulator_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_looper_failures(void)
{
    asig_sample data[129] = {0};
    asig_table table, env, invalid;
    asig_table_init(&table, data, 128, 8000);
    asig_table_init(&env, data, 128, 8000);
    memset(&invalid, 0, sizeof(invalid));
    double rate = 8000;
    int frames = 17;
    uint32_t seed = 123;
    for (int fail = 0; fail < 8; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_looper self;
        asig_status status = asig_looper_init(&self, rate, frames, &table, 1, 0, 1, 2, 1, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            const asig_table *previous = self.table;
            assert(asig_looper_set_table(&self, &invalid) == ASIG_INVALID_ARGUMENT);
            assert(self.table == previous);
            asig_sample short_data[1] = {0};
            asig_stream short_stream;
            asig_stream_init(&short_stream, 1, short_data, NULL, NULL);
            assert(asig_looper_set_pitch(&self, 2, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(self.pitch == 1);
            table.size = env.size = 1;
            asig_looper_process(&self);
            table.size = env.size = 128;
        }

        asig_looper_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_granule_failures(void)
{
    asig_sample data[129] = {0};
    asig_table table, env, invalid;
    asig_table_init(&table, data, 128, 8000);
    asig_table_init(&env, data, 128, 8000);
    memset(&invalid, 0, sizeof(invalid));
    double rate = 8000;
    int frames = 17;
    uint32_t seed = 123;
    for (int fail = 0; fail < 8; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_granule self;
        asig_status status = asig_granule_init(&self, rate, frames, &table, &env, &seed, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            const asig_table *previous = self.table;
            assert(asig_granule_set_table(&self, &invalid) == ASIG_INVALID_ARGUMENT);
            assert(self.table == previous);
            asig_sample short_data[1] = {0};
            asig_stream short_stream;
            asig_stream_init(&short_stream, 1, short_data, NULL, NULL);
            assert(asig_granule_set_pitch(&self, 2, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(self.pitch == 1);
            table.size = env.size = 1;
            asig_granule_process(&self);
            table.size = env.size = 128;
        }

        asig_granule_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_particle_failures(void)
{
    asig_sample data[129] = {0};
    asig_table table, env, invalid;
    asig_table_init(&table, data, 128, 8000);
    asig_table_init(&env, data, 128, 8000);
    memset(&invalid, 0, sizeof(invalid));
    double rate = 8000;
    int frames = 17;
    uint32_t seed = 123;
    for (int fail = 0; fail < 8; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_particle self;
        asig_status status = asig_particle_init(&self, rate, frames, &table, &env, 3, &seed, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            const asig_table *previous = self.table;
            assert(asig_particle_set_table(&self, &invalid) == ASIG_INVALID_ARGUMENT);
            assert(self.table == previous);
            asig_sample short_data[1] = {0};
            asig_stream short_stream;
            asig_stream_init(&short_stream, 1, short_data, NULL, NULL);
            assert(asig_particle_set_pitch(&self, 2, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(self.pitch == 1);
            table.size = env.size = 1;
            asig_particle_process(&self);
            table.size = env.size = 128;
        }

        asig_particle_destroy(&self);
        assert(state.live == 0);
    }
}

/* Preserve guarded interpolation at endpoints and after live resource shrink in all four kernels. */
static void test_particle_guarded_reads(void)
{
    asig_sample data[5] = {1, 3, 5, 7, 11};
    asig_sample envelope[5] = {1, 1, 1, 1, 1};
    const asig_sample positions[] = {.5, 3.5, 4, 4.5, 5, -.25};
    const asig_sample expected[] = {2, 9, 11, 5.5, 0, .5};
    asig_sample density[1] = {0};
    asig_stream control;
    asig_table table, env;
    asig_table_init(&table, data, 4, 48000);
    asig_table_init(&env, envelope, 4, 48000);
    asig_stream_init(&control, 1, density, NULL, NULL);

    for (int channels = 1; channels <= 2; channels++)
    {
        for (int audio = 0; audio <= 1; audio++)
        {
            uint32_t seed = 123;
            asig_particle self;
            assert(asig_particle_init(&self, 48000, 1, &table, &env, channels, &seed, NULL) == ASIG_OK);
            assert(asig_particle_set_dens(&self, 0, audio ? &control : NULL) == ASIG_OK);
            self.timer = 0;
            self.num = 1;
            self.amp1[0] = 1;
            self.amp2[0] = .5;
            self.k1[0] = 0;
            self.k2[0] = 1;

            for (int i = 0; i < 6; i++)
            {
                self.flags[0] = 1;
                self.phase[0] = .25;
                self.gpos[0] = positions[i];
                asig_particle_process(&self);
                assert(self.base.samples[0] == expected[i]);

                if (channels == 2)
                {
                    assert(self.base.samples[1] == expected[i] * .5);
                }
            }

            /* Replace the live descriptor with a physically smaller guarded allocation. */
            asig_sample *smaller = malloc(3 * sizeof(*smaller));
            assert(smaller);
            smaller[0] = smaller[1] = smaller[2] = 1;
            table.data = smaller;
            table.size = 2;
            self.flags[0] = 1;
            self.gpos[0] = 3.5;
            asig_particle_process(&self);
            assert(self.base.samples[0] == 0);
            table.data = data;
            table.size = 4;
            free(smaller);
            /* Nonfinite positions must retain checked interpolation without unsafe casts. */
            self.flags[0] = 1;
            self.phase[0] = .25;
            self.gpos[0] = NAN;
            asig_particle_process(&self);
            assert(isnan(self.base.samples[0]));
            self.flags[0] = 1;
            self.gpos[0] = INFINITY;
            asig_particle_process(&self);
            assert(isinf(self.base.samples[0]));
            self.flags[0] = 1;
            self.gpos[0] = .5;
            self.phase[0] = NAN;
            asig_particle_process(&self);
            assert(isnan(self.base.samples[0]));

            /* Exercise the final interpolation pair and a physically smaller envelope. */
            envelope[0] = 0;
            envelope[1] = .5;
            envelope[2] = 1;
            envelope[3] = .5;
            envelope[4] = 0;
            self.flags[0] = 1;
            self.phase[0] = .875;
            asig_particle_process(&self);
            assert(self.base.samples[0] == .5);
            self.flags[0] = 1;
            self.phase[0] = 1;
            asig_particle_process(&self);
            assert(self.base.samples[0] == 0);
            smaller = malloc(3 * sizeof(*smaller));
            assert(smaller);
            smaller[0] = 0;
            smaller[1] = 1;
            smaller[2] = .5;
            env.data = smaller;
            env.size = 2;
            self.flags[0] = 1;
            self.phase[0] = .75;
            asig_particle_process(&self);
            assert(self.base.samples[0] == 1.5);
            env.data = envelope;
            env.size = 4;
            free(smaller);
            for (int i = 0; i < 5; i++)
            {
                envelope[i] = 1;
            }

            asig_particle_destroy(&self);
        }
    }
}

static void test_particle2_guarded_reads(void)
{
    asig_sample data[5] = {1, 3, 5, 7, 11};
    asig_sample envelope[5] = {1, 1, 1, 1, 1};
    const asig_sample positions[] = {.5, 3.5, 4, 4.5, 5, -.25};
    const asig_sample expected[] = {2, 9, 11, 5.5, 0, .5};
    asig_sample density[1] = {0};
    asig_stream control;
    asig_table table, env;
    asig_table_init(&table, data, 4, 48000);
    asig_table_init(&env, envelope, 4, 48000);
    asig_stream_init(&control, 1, density, NULL, NULL);
    for (int channels = 1; channels <= 2; channels++)
    {
        for (int audio = 0; audio <= 1; audio++)
        {
            uint32_t seed = 123;
            asig_particle2 self;
            assert(asig_particle2_init(&self, 48000, 1, &table, &env, channels, &seed, NULL) == ASIG_OK);
            assert(asig_particle2_set_dens(&self, 0, audio ? &control : NULL) == ASIG_OK);
            self.timer = 0;
            self.num = 1;
            self.b0[0] = self.a0[0] = self.qcomp[0] = 1;
            self.amp1[0] = 1;
            self.amp2[0] = .5;
            self.k1[0] = 0;
            self.k2[0] = 1;
            for (int i = 0; i < 6; i++)
            {
                self.flags[0] = 1;
                self.phase[0] = .25;
                self.gpos[0] = positions[i];
                asig_particle2_process(&self);
                assert(self.base.samples[0] == expected[i]);
                if (channels == 2)
                {
                    assert(self.base.samples[1] == expected[i] * .5);
                }
            }

            /* Replace the live descriptor with a physically smaller guarded allocation. */
            asig_sample *smaller = malloc(3 * sizeof(*smaller));
            assert(smaller);
            smaller[0] = smaller[1] = smaller[2] = 1;
            table.data = smaller;
            table.size = 2;
            self.flags[0] = 1;
            self.gpos[0] = 3.5;
            asig_particle2_process(&self);
            assert(self.base.samples[0] == 0);
            table.data = data;
            table.size = 4;
            free(smaller);
            asig_particle2_destroy(&self);
        }
    }
}

static void test_particle2_failures(void)
{
    asig_sample data[129] = {0};
    asig_table table, env, invalid;
    asig_table_init(&table, data, 128, 8000);
    asig_table_init(&env, data, 128, 8000);
    memset(&invalid, 0, sizeof(invalid));
    double rate = 8000;
    int frames = 17;
    uint32_t seed = 123;
    for (int fail = 0; fail < 8; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_particle2 self;
        asig_status status = asig_particle2_init(&self, rate, frames, &table, &env, 3, &seed, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            const asig_table *previous = self.table;
            assert(asig_particle2_set_table(&self, &invalid) == ASIG_INVALID_ARGUMENT);
            assert(self.table == previous);
            asig_sample short_data[1] = {0};
            asig_stream short_stream;
            asig_stream_init(&short_stream, 1, short_data, NULL, NULL);
            assert(asig_particle2_set_pitch(&self, 2, &short_stream) == ASIG_INVALID_ARGUMENT);
            assert(self.pitch == 1);
            table.size = env.size = 1;
            asig_particle2_process(&self);
            table.size = env.size = 128;
        }

        asig_particle2_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_configuration_snapshots(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 1) == ASIG_OK);
    asig_sample data[129] = {0};
    asig_table table;
    asig_table_init(&table, data, 128, 8000);
    uint32_t seed = 1;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_granulator granulator;
        assert(asig_granulator_init_from_server(&granulator, &server, &table, &table, 4, .015, &seed, NULL) == ASIG_OK);
        asig_looper looper;
        assert(asig_looper_init_from_server(&looper, &server, &table, 1, 0, 1, 2, 1, NULL) == ASIG_OK);
        asig_granule granule;
        assert(asig_granule_init_from_server(&granule, &server, &table, &table, &seed, NULL) == ASIG_OK);
        asig_particle particle;
        assert(asig_particle_init_from_server(&particle, &server, &table, &table, 3, &seed, NULL) == ASIG_OK);
        asig_particle2 particle2;
        assert(asig_particle2_init_from_server(&particle2, &server, &table, &table, 3, &seed, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(granulator.base.sr == (factor == 2 ? 16000 : 4000));
        assert(granulator.base.bufsize == (factor == 2 ? 36 : 9));
        asig_granulator_destroy(&granulator);
        assert(looper.base.sr == (factor == 2 ? 16000 : 4000));
        assert(looper.base.bufsize == (factor == 2 ? 36 : 9));
        asig_looper_destroy(&looper);
        assert(granule.base.sr == (factor == 2 ? 16000 : 4000));
        assert(granule.base.bufsize == (factor == 2 ? 36 : 9));
        asig_granule_destroy(&granule);
        assert(particle.base.sr == (factor == 2 ? 16000 : 4000));
        assert(particle.base.bufsize == (factor == 2 ? 36 : 9));
        asig_particle_destroy(&particle);
        assert(particle2.base.sr == (factor == 2 ? 16000 : 4000));
        assert(particle2.base.bufsize == (factor == 2 ? 36 : 9));
        asig_particle2_destroy(&particle2);
    }

    asig_server_destroy(&server);
}

int main(void)
{
    test_configuration_snapshots();
    test_granulator_failures();
    test_looper_failures();
    test_granule_failures();
    test_particle_guarded_reads();
    test_particle_failures();
    test_particle2_guarded_reads();
    test_particle2_failures();
    return 0;
}
