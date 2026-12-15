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

#include "degrade.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Count owned output allocations and inject allocation failure. */
typedef struct
{
    int calls, live, fail_at;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    if (++state->calls == state->fail_at)
    {
        return NULL;
    }

    void *pointer = malloc(bytes);
    if (pointer)
    {
        state->live++;
    }

    return pointer;
}

static void *resize(void *context, void *pointer, size_t bytes)
{
    if (!pointer)
    {
        return allocate(context, bytes);
    }

    allocation_state *state = context;
    if (++state->calls == state->fail_at)
    {
        return NULL;
    }

    return realloc(pointer, bytes);
}

static void release(void *context, void *pointer)
{
    allocation_state *state = context;
    if (pointer)
    {
        assert(state->live > 0);
        state->live--;
        free(pointer);
    }
}

static void test_validation_and_allocations(void)
{
    asig_sample data[17] = {0};
    asig_stream input, short_input;
    asig_stream_init(&input, 17, data, NULL, NULL);
    asig_stream_init(&short_input, 16, data, NULL, NULL);
    asig_degrade self;
    assert(asig_degrade_init(NULL, 48000, 17, &input, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_degrade_init(&self, 48000, 17, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    asig_degrade_destroy(&self);
    assert(asig_degrade_init(&self, 48000, 17, &short_input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_degrade_destroy(&self);
    assert(asig_degrade_init(&self, 48000, 0, &input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_degrade_destroy(&self);
    assert(asig_degrade_init(&self, 48000, -1, &input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_degrade_destroy(&self);
    const double bad_rates[] = {0, -1, NAN, INFINITY};
    for (size_t i = 0; i < sizeof(bad_rates) / sizeof(bad_rates[0]); ++i)
    {
        assert(asig_degrade_init(&self, bad_rates[i], 17, &input, NULL) == ASIG_INVALID_ARGUMENT);
        asig_degrade_destroy(&self);
    }

    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_allocator invalid = allocator;
    invalid.alloc = NULL;
    assert(asig_degrade_init(&self, 48000, 17, &input, &invalid) == ASIG_INVALID_ARGUMENT);
    asig_degrade_destroy(&self);
    assert(!state.calls && !state.live);
    state.fail_at = 1;
    assert(asig_degrade_init(&self, 48000, 17, &input, &allocator) == ASIG_OUT_OF_MEMORY);
    asig_degrade_destroy(&self);
    asig_degrade_destroy(&self);
    assert(state.calls == 1 && state.live == 0);
    state.fail_at = 0;
    assert(asig_degrade_init(&self, 48000, 17, &input, &allocator) == ASIG_OK);
    assert(self.bit_depth == 16 && self.sr_scale == 1 && self.value == 0 && self.samps_count == 0);
    assert(!self.base.stream.active && !self.base.stream.server && self.base.mul == 1 && self.base.add == 0);
    assert(asig_degrade_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_degrade_set_input(&self, &short_input) == ASIG_INVALID_ARGUMENT);
    assert(asig_degrade_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_degrade_set_bit_depth_stream(&self, &short_input) == ASIG_INVALID_ARGUMENT);
    assert(asig_degrade_set_sr_scale_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_degrade_set_bit_depth_stream(&self, &input) == ASIG_OK);
    assert(asig_degrade_set_bit_depth(&self, NAN) == ASIG_INVALID_ARGUMENT);
    assert(self.bit_depth_stream == &input && self.bit_depth == 16);
    assert(asig_degrade_set_sr_scale_stream(&self, &input) == ASIG_OK);
    assert(asig_degrade_set_sr_scale(&self, NAN) == ASIG_INVALID_ARGUMENT);
    assert(self.sr_scale_stream == &input && self.sr_scale == 1);
    assert(asig_degrade_set_bit_depth_stream(&self, NULL) == ASIG_OK);
    assert(asig_degrade_set_sr_scale_stream(&self, NULL) == ASIG_OK);
    int calls = state.calls;
    asig_degrade_process(&self);
    assert(state.calls == calls);
    asig_degrade_destroy(&self);
    assert(state.live == 0);
    asig_degrade_destroy(NULL);
}

/* Independent expected arithmetic preserves combined-expression rounding for all nine modes. */

static void test_unsafe_conversions_and_recovery(void)
{
    asig_sample data[1] = {0.25};
    asig_sample bits[1] = {NAN};
    asig_sample scales[1] = {NAN};
    asig_stream input, bit_source, scale_source;
    asig_stream_init(&input, 1, data, NULL, NULL);
    asig_stream_init(&bit_source, 1, bits, NULL, NULL);
    asig_stream_init(&scale_source, 1, scales, NULL, NULL);
    asig_degrade self;
    assert(asig_degrade_init(&self, 48000, 1, &input, NULL) == ASIG_OK);
    assert(asig_degrade_set_bit_depth_stream(&self, &bit_source) == ASIG_OK);
    assert(asig_degrade_set_sr_scale_stream(&self, &scale_source) == ASIG_OK);
    asig_degrade_process(&self);
    assert(self.value == 0.25);
    assert(asig_degrade_set_bit_depth(&self, 32) == ASIG_OK);
    assert(asig_degrade_set_sr_scale(&self, 1) == ASIG_OK);
    const asig_sample unsafe[] = {1, NAN, INFINITY, -INFINITY, FLT_MAX, -FLT_MAX};
    for (size_t i = 0; i < sizeof(unsafe) / sizeof(unsafe[0]); ++i)
    {
        data[0] = unsafe[i];
        asig_degrade_process(&self);
        assert(self.value == 0 && self.base.data[0] == 0);
        data[0] = 0.25;
        asig_degrade_process(&self);
        assert(self.value == 0.25);
    }

    data[0] = -0.75;
    assert(asig_degrade_set_bit_depth(&self, 1) == ASIG_OK);
    asig_degrade_process(&self);
    assert(self.value == 0);
    data[0] = 0.75;
    asig_degrade_process(&self);
    assert(self.value == 1);
    asig_degrade_destroy(&self);
    assert(asig_degrade_init(&self, 1e-300, 1, &input, NULL) == ASIG_OK);
    assert(asig_degrade_set_sr_scale(&self, 1.0 / 1024) == ASIG_OK);
    asig_degrade_process(&self);
    assert(isfinite(self.base.data[0]));
    asig_degrade_destroy(&self);
}

static void test_server_and_input_replacement(void)
{
    asig_sample data[34] = {0};
    asig_sample other_data[34];
    for (int i = 0; i < 34; ++i)
    {
        other_data[i] = (asig_sample)(0.1 + i * 0.01);
    }

    asig_stream input, other;
    asig_stream_init(&input, 34, data, NULL, NULL);
    asig_stream_init(&other, 34, other_data, NULL, NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 17, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_degrade self;
    assert(asig_degrade_init_from_server(&self, &server, &input, NULL) == ASIG_OK);
    assert(self.base.sr == 96000 && self.base.bufsize == 34);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 34);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_degrade_destroy(&self);
    assert(server.stream_count == 0);
    assert(asig_degrade_init_from_server(&self, &server, &input, NULL) == ASIG_OK);
    assert(asig_degrade_set_sr_scale(&self, 0.25) == ASIG_OK);
    asig_degrade_process(&self);
    int old_count = self.samps_count;
    assert(asig_degrade_set_input(&self, &other) == ASIG_OK);
    assert(self.samps_count == old_count);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 0, 0, 0);
    float output[17];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.samps_count == old_count);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.value != 0);
    asig_sample old_value = self.value;
    old_count = self.samps_count;
    asig_object_stop(&self.base);
    asig_object_play(&self.base);
    assert(self.samps_count == old_count && self.value == old_value);
    asig_server_destroy(&server);
    assert(!self.base.stream.server);
    asig_degrade_destroy(&self);
}

int main(void)
{
    test_validation_and_allocations();

    test_unsafe_conversions_and_recovery();
    test_server_and_input_replacement();
    puts("Degrade: four control modes, arithmetic, conversions and scheduling passed");

    return 0;
}
