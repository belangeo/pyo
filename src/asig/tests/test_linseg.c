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

#include "linseg.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Count every allocation/free and inject failures at each preparation step. */
typedef struct
{
    int calls, frees, live, fail_at;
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
        state->frees++;
        free(pointer);
    }
}

static void test_validation_and_allocations(void)
{
    double times[] = {0, 0.001};
    double targets[] = {0.123456789, 1};
    asig_linseg self;
    assert(asig_linseg_init(NULL, 48000, 17, times, targets, 2, 0, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_linseg_init(&self, 48000, 17, NULL, targets, 2, 0, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_linseg_destroy(&self);
    assert(asig_linseg_init(&self, 48000, 17, times, NULL, 2, 0, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_linseg_destroy(&self);
    assert(asig_linseg_init(&self, 48000, 17, times, targets, 0, 0, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_linseg_destroy(&self);
    assert(asig_linseg_init(&self, 48000, 0, times, targets, 2, 0, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_linseg_destroy(&self);
    const double bad_rates[] = {0, -1, NAN, INFINITY};
    for (size_t i = 0; i < sizeof(bad_rates) / sizeof(bad_rates[0]); ++i)
    {
        assert(asig_linseg_init(&self, bad_rates[i], 17, times, targets, 2, 0, 0, NULL) == ASIG_INVALID_ARGUMENT);
        asig_linseg_destroy(&self);
    }

    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    for (int failure = 1; failure <= 2; ++failure)
    {
        state.calls = 0;
        state.fail_at = failure;
        assert(asig_linseg_init(&self, 48000, 17, times, targets, 2, 0, 0, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_linseg_destroy(&self);
        asig_linseg_destroy(&self);
        assert(state.live == 0);
    }

    state.fail_at = 0;
    assert(asig_linseg_init(&self, 48000, 17, times, targets, 2, 0, 1, &allocator) == ASIG_OK);
    assert(!self.base.stream.active && !self.base.stream.server && self.current_value == 0 && self.new_list == 1);
    assert(self.base.mul == 1 && self.base.add == 0 && self.ok_to_pause == 0);
    for (int i = 0; i < 17; ++i)
    {
        assert(self.base.data[i] == (asig_sample)targets[0]);
    }

    asig_linseg_pause(&self);
    assert(self.flag == 0);
    asig_linseg_restart(&self);
    assert(self.flag == 1 && self.ok_to_pause == 1 && self.current_value == targets[0] && !self.new_list);
    double *previous = self.storage;
    state.fail_at = state.calls + 1;
    assert(asig_linseg_set_points(&self, times, targets, 2) == ASIG_OUT_OF_MEMORY);
    assert(self.storage == previous && !self.new_list && !self.pending_count);
    state.fail_at = 0;
    assert(asig_linseg_set_points(&self, times, targets, 2) == ASIG_OK);
    assert(self.storage == previous && self.pending_count == 2 && self.new_list);
    assert(asig_linseg_set_points(&self, NULL, targets, 2) == ASIG_INVALID_ARGUMENT);
    assert(self.pending_count == 2);
    int calls = state.calls;
    int frees = state.frees;
    asig_linseg_restart(&self);
    assert(self.storage != previous && self.pending_storage == previous && !self.pending_count && !self.new_list);
    asig_linseg_process(&self);
    assert(state.calls == calls && state.frees == frees);
    asig_linseg_destroy(&self);
    assert(state.live == 0);
    asig_linseg_destroy(NULL);
    asig_linseg_play(NULL);
    asig_linseg_stop(NULL);
    asig_linseg_restart(NULL);
    asig_linseg_clear(NULL);
    asig_linseg_pause(NULL);
    asig_linseg_prepare_stop(NULL);
}

static void test_server_and_snapshot_lifetimes(void)
{
    double times[] = {0, 0.1};
    double targets[] = {0.25, 1};
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 17, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_linseg self;
    assert(asig_linseg_init_from_server(&self, &server, times, targets, 2, 0, 0, NULL) == ASIG_OK);
    assert(self.base.sr == 96000 && self.base.bufsize == 34);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 34);
    targets[0] = 99;
    asig_linseg_restart(&self);
    assert(self.current_value == 0.25);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_linseg_destroy(&self);
    assert(server.stream_count == 0);
    targets[0] = 0.25;
    assert(asig_linseg_init_from_server(&self, &server, times, targets, 2, 0, 0, NULL) == ASIG_OK);
    double next_times[] = {0, 0.01};
    double next_targets[] = {-0.5, 0.75};
    assert(asig_linseg_set_points(&self, next_times, next_targets, 2) == ASIG_OK);
    next_targets[0] = 999;
    asig_linseg_restart(&self);
    assert(self.current_value == -0.5);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_stream_start(&self.base.stream, 1, 1, 0, 0);
    float output[17];
    asig_server_process(&server, output, NULL, NULL);
    assert(self.current_time == 0);
    asig_server_process(&server, output, NULL, NULL);
    assert(self.current_time > 0 && !self.base.stream.active && self.ok_to_pause == 0);
    for (int i = 0; i < 17; ++i)
    {
        assert(self.base.data[i] == 0);
    }

    int flag = self.flag;
    asig_linseg_pause(&self);
    assert(self.flag == flag);
    asig_linseg_play(&self);
    assert(self.current_time == 0 && self.ok_to_pause == 1 && self.base.stream.active);
    asig_linseg_prepare_stop(&self);
    assert(self.base.stream.active && self.current_time == 0 && self.ok_to_pause == 0);
    asig_server_destroy(&server);
    assert(self.base.stream.server == NULL);
    asig_linseg_destroy(&self);
}

int main(void)
{
    test_validation_and_allocations();

    test_server_and_snapshot_lifetimes();
    puts("Linseg: points, pause, arithmetic, allocation and scheduling passed");

    return 0;
}
