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

#include <limits.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Fault injection and callback allocation accounting. */
typedef struct
{
    int remaining;
    int calls;
    int live;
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
    state->live += memory != NULL;

    return memory;
}

static void *resize(void *context, void *memory, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;

    return realloc(memory, bytes);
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

static void near(asig_sample actual, asig_sample expected)
{
#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual - expected) <= 1e-12 * (1 + fabs(expected)));
#else
    assert(fabs(actual - expected) <= 2e-6 * (1 + fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

/* Compare arithmetic independently after each original generator has completed its block. */

/* Exercise every scalar/stream control combination independently from the original kernels. */

/* Every allocation failure and rejected connection leaves destroyable or unchanged state. */
static void test_failures_and_connections(void)
{
    asig_sample samples[18] = {0};
    asig_table table;
    asig_table_init(&table, samples, 8, 44100);
    uint32_t random = 42;
    asig_osc_bank self;
    for (int fail = 0; fail < 4; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_osc_bank_init(&self, 44100, 17, &table, 24, 1, &random, &allocator);
        assert(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        assert(random == 42);
        asig_osc_bank_destroy(&self);
        asig_osc_bank_destroy(&self);
        assert(state.live == 0);
    }

    const double rates[] = {0, -1, NAN, INFINITY};
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        assert(asig_osc_bank_init(&self, rates[i], 17, &table, 24, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
        asig_osc_bank_destroy(&self);
    }

    assert(asig_osc_bank_init(&self, 44100, 0, &table, 24, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_bank_destroy(&self);
    assert(asig_osc_bank_init(&self, 44100, 17, &table, 0, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_bank_destroy(&self);
    assert(asig_osc_bank_init(&self, 44100, 17, &table, -1, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_bank_destroy(&self);
    assert(asig_osc_bank_init(NULL, 44100, 17, &table, 24, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_init_from_server(&self, NULL, &table, 24, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_bank_destroy(&self);
    asig_allocator invalid_allocator = {0};
    assert(asig_osc_bank_init(&self, 44100, 17, &table, 24, 0, &random, &invalid_allocator)
           == ASIG_INVALID_ARGUMENT);
    asig_osc_bank_destroy(&self);
    asig_table invalid = table;
    invalid.size = (size_t)INT_MAX + 1;
    assert(asig_osc_bank_init(&self, 44100, 17, &invalid, 24, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_bank_destroy(&self);
    invalid.size = 0;
    assert(asig_osc_bank_init(&self, 44100, 17, &invalid, 24, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_bank_destroy(&self);
    assert(asig_osc_bank_set_table(NULL, &table) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_random_state(NULL, &random) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_fjit(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_table(&self, &table) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_random_state(&self, &random) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_fjit(&self, 1) == ASIG_INVALID_ARGUMENT);
    asig_stream source, short_source, detached;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    asig_stream_init(&short_source, 1, samples, NULL, NULL);
    asig_stream_init(&detached, 17, NULL, NULL, NULL);
    assert(asig_osc_bank_init(&self, 44100, 17, &table, 24, 1, &random, NULL) == ASIG_OK);
    assert(asig_osc_bank_set_table(&self, &invalid) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    assert(self.table == &table);
    assert(asig_osc_bank_set_freq(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_bank_set_freq(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_freq(&self, .4, &detached) == ASIG_INVALID_ARGUMENT);
    assert(self.freq == .3 && self.freq_stream == &source);
    assert(asig_osc_bank_set_freq(NULL, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_spread(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_bank_set_spread(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_spread(&self, .4, &detached) == ASIG_INVALID_ARGUMENT);
    assert(self.spread == .3 && self.spread_stream == &source);
    assert(asig_osc_bank_set_spread(NULL, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_slope(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_bank_set_slope(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_slope(&self, .4, &detached) == ASIG_INVALID_ARGUMENT);
    assert(self.slope == .3 && self.slope_stream == &source);
    assert(asig_osc_bank_set_slope(NULL, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_frndf(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_bank_set_frndf(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_frndf(&self, .4, &detached) == ASIG_INVALID_ARGUMENT);
    assert(self.frndf == .3 && self.frndf_stream == &source);
    assert(asig_osc_bank_set_frndf(NULL, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_frnda(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_bank_set_frnda(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_frnda(&self, .4, &detached) == ASIG_INVALID_ARGUMENT);
    assert(self.frnda == .3 && self.frnda_stream == &source);
    assert(asig_osc_bank_set_frnda(NULL, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_arndf(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_bank_set_arndf(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_arndf(&self, .4, &detached) == ASIG_INVALID_ARGUMENT);
    assert(self.arndf == .3 && self.arndf_stream == &source);
    assert(asig_osc_bank_set_arndf(NULL, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_arnda(&self, .3, &source) == ASIG_OK);
    assert(asig_osc_bank_set_arnda(&self, .4, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_arnda(&self, .4, &detached) == ASIG_INVALID_ARGUMENT);
    assert(self.arnda == .3 && self.arnda_stream == &source);
    assert(asig_osc_bank_set_arnda(NULL, .4, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_bank_destroy(&self);
    assert(asig_osc_bank_set_freq(&self, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_spread(&self, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_slope(&self, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_frndf(&self, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_frnda(&self, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_arndf(&self, .4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_osc_bank_set_arnda(&self, .4, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_bank_destroy(NULL);
    assert(random == 42);
}

/* Exact negative periods, extreme phases and invalidated live descriptors remain bounded. */
static void test_phase_limits_and_live_table(void)
{
    asig_sample samples[] = {.25, .75, -.5, .25};
    asig_sample replacement[] = {-.4, -.4};
    asig_table table, other;
    asig_table_init(&table, samples, 3, 48000);
    asig_table_init(&other, replacement, 1, 48000);
    uint32_t random = 42;
    asig_osc_bank self;
    assert(asig_osc_bank_init(&self, 48000, 17, &table, 1, 0, &random, NULL) == ASIG_OK);
    assert(asig_osc_bank_set_freq(&self, 0, NULL) == ASIG_OK);
    asig_osc_bank_process(&self);
    const asig_sample phases[] = {-3, 3, -6, 6, 1e30, -1e30, NAN, INFINITY, -INFINITY};
    for (size_t j = 0; j < sizeof(phases) / sizeof(phases[0]); j++)
    {
        self.pointer_pos[0] = phases[j];
        asig_osc_bank_process(&self);
        for (int i = 0; i < self.base.bufsize; i++)
        {
            assert(isfinite(self.base.data[i]));
        }

        assert(self.pointer_pos[0] >= 0 && self.pointer_pos[0] < 3);
    }

    self.pointer_pos[0] = -3;
    asig_osc_bank_process(&self);
    near(self.base.data[0], samples[0]);
    assert(asig_osc_bank_set_freq(&self, INFINITY, NULL) == ASIG_OK);
    asig_osc_bank_process(&self);
    for (int i = 0; i < self.base.bufsize; i++)
    {
        assert(isfinite(self.base.data[i]));
    }

    assert(asig_osc_bank_set_freq(&self, -48000, NULL) == ASIG_OK);
    assert(asig_osc_bank_set_table(&self, &other) == ASIG_OK);
    asig_osc_bank_process(&self);
    for (int i = 0; i < self.base.bufsize; i++)
    {
        near(self.base.data[i], -.4);
    }

    asig_sample phase = self.pointer_pos[0];
    asig_sample *data = other.data;
    other.data = NULL;
    asig_object_set_add(&self.base, .1);
    asig_osc_bank_process(&self);
    assert(self.pointer_pos[0] == phase && random == 42);
    for (int i = 0; i < self.base.bufsize; i++)
    {
        near(self.base.data[i], .1);
    }

    other.data = data;
    asig_osc_bank_process(&self);
    near(self.base.data[0], -.3);
    asig_osc_bank_destroy(&self);
}

static void test_server_and_isolation(void)
{
    asig_sample samples[] = {.25, .75, -.5, .25};
    asig_table table;
    asig_table_init(&table, samples, 3, 8000);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    uint32_t random = 42;
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_osc_bank self;
        assert(asig_osc_bank_init_from_server(&self, &server, &table, 5, 1, &random, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == (factor == 2 ? 16000 : 4000));
        assert(self.base.bufsize == (factor == 2 ? 36 : 9));
        asig_osc_bank_process(&self);
        asig_osc_bank_destroy(&self);
    }

    asig_osc_bank self, other;
    assert(asig_osc_bank_init_from_server(&self, &server, &table, 5, 0, &random, NULL) == ASIG_OK);
    assert(asig_osc_bank_init_from_server(&other, &server, &table, 3, 0, NULL, NULL) == ASIG_OK);
    assert(self.base.data != other.base.data && self.workspace != other.workspace);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &other.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 2, 0, 1);
    asig_object_out(&other.base, 1);
    float output[36];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.pointer_pos[0] == 0 && other.pointer_pos[0] != 0);
    for (int block = 0; block < 3; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(!self.base.stream.active && other.base.stream.active);
    asig_sample phase = self.pointer_pos[0];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.pointer_pos[0] == phase);
    asig_object_play(&self.base);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.pointer_pos[0] != phase);
    asig_osc_bank_destroy(&self);
    asig_osc_bank_destroy(&other);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{
    const double rates[] = {8000, 44100, 48000};
    const int frames[] = {1, 17, 64};
    const int stages[] = {1, 5, 24};
    test_failures_and_connections();
    test_phase_limits_and_live_table();
    test_server_and_isolation();

    return 0;
}
