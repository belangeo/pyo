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

/* Compare arithmetic independently after each original generator has completed its block. */

static void test_noise_failures(void)
{
    uint32_t random = 42;
    asig_noise self;
    for (int fail = 0; fail < 3; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_noise_init(&self, 44100, 17, &random, UINT32_MAX, &allocator);
        assert(status == (fail == 0 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        assert(random == 42);
        asig_noise_destroy(&self);
        asig_noise_destroy(&self);
        assert(state.live == 0);
    }

    const double rates[] = {0, -1, NAN, INFINITY};
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        assert(asig_noise_init(&self, rates[i], 17, &random, UINT32_MAX, NULL) == ASIG_INVALID_ARGUMENT);
        asig_noise_destroy(&self);
    }

    assert(asig_noise_init(&self, 44100, 0, &random, UINT32_MAX, NULL) == ASIG_INVALID_ARGUMENT);
    asig_noise_destroy(&self);
    assert(asig_noise_init(&self, 44100, -1, &random, UINT32_MAX, NULL) == ASIG_INVALID_ARGUMENT);
    asig_noise_destroy(&self);
    assert(asig_noise_init(NULL, 44100, 17, &random, UINT32_MAX, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_noise_init_from_server(&self, NULL, &random, UINT32_MAX, NULL) == ASIG_INVALID_ARGUMENT);
    asig_noise_destroy(&self);
    assert(asig_noise_set_random_state(&self, &random) == ASIG_INVALID_ARGUMENT);
    assert(asig_noise_set_random_state(NULL, &random) == ASIG_INVALID_ARGUMENT);
    asig_allocator invalid = {0};
    assert(asig_noise_init(&self, 44100, 17, &random, UINT32_MAX, &invalid) == ASIG_INVALID_ARGUMENT);
    asig_noise_destroy(&self);
    assert(random == 42);
    asig_noise_destroy(NULL);
}

static void test_pink_noise_failures(void)
{
    uint32_t random = 42;
    asig_pink_noise self;
    for (int fail = 0; fail < 3; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_pink_noise_init(&self, 44100, 17, &random, &allocator);
        assert(status == (fail == 0 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        assert(random == 42);
        asig_pink_noise_destroy(&self);
        asig_pink_noise_destroy(&self);
        assert(state.live == 0);
    }

    const double rates[] = {0, -1, NAN, INFINITY};
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        assert(asig_pink_noise_init(&self, rates[i], 17, &random, NULL) == ASIG_INVALID_ARGUMENT);
        asig_pink_noise_destroy(&self);
    }

    assert(asig_pink_noise_init(&self, 44100, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pink_noise_destroy(&self);
    assert(asig_pink_noise_init(&self, 44100, -1, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pink_noise_destroy(&self);
    assert(asig_pink_noise_init(NULL, 44100, 17, &random, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_pink_noise_init_from_server(&self, NULL, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_pink_noise_destroy(&self);
    assert(asig_pink_noise_set_random_state(&self, &random) == ASIG_INVALID_ARGUMENT);
    assert(asig_pink_noise_set_random_state(NULL, &random) == ASIG_INVALID_ARGUMENT);
    asig_allocator invalid = {0};
    assert(asig_pink_noise_init(&self, 44100, 17, &random, &invalid) == ASIG_INVALID_ARGUMENT);
    asig_pink_noise_destroy(&self);
    assert(random == 42);
    asig_pink_noise_destroy(NULL);
}

static void test_brown_noise_failures(void)
{
    uint32_t random = 42;
    asig_brown_noise self;
    for (int fail = 0; fail < 3; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_status status = asig_brown_noise_init(&self, 44100, 17, &random, &allocator);
        assert(status == (fail == 0 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        assert(random == 42);
        asig_brown_noise_destroy(&self);
        asig_brown_noise_destroy(&self);
        assert(state.live == 0);
    }

    const double rates[] = {0, -1, NAN, INFINITY};
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        assert(asig_brown_noise_init(&self, rates[i], 17, &random, NULL) == ASIG_INVALID_ARGUMENT);
        asig_brown_noise_destroy(&self);
    }

    assert(asig_brown_noise_init(&self, 44100, 0, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_brown_noise_destroy(&self);
    assert(asig_brown_noise_init(&self, 44100, -1, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_brown_noise_destroy(&self);
    assert(asig_brown_noise_init(NULL, 44100, 17, &random, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_brown_noise_init_from_server(&self, NULL, &random, NULL) == ASIG_INVALID_ARGUMENT);
    asig_brown_noise_destroy(&self);
    assert(asig_brown_noise_set_random_state(&self, &random) == ASIG_INVALID_ARGUMENT);
    assert(asig_brown_noise_set_random_state(NULL, &random) == ASIG_INVALID_ARGUMENT);
    asig_allocator invalid = {0};
    assert(asig_brown_noise_init(&self, 44100, 17, &random, &invalid) == ASIG_INVALID_ARGUMENT);
    asig_brown_noise_destroy(&self);
    assert(random == 42);
    asig_brown_noise_destroy(NULL);
}

/* Shared draw order, inactive scheduling and history retention across stop/restart. */

int main(void)
{
    const double rates[] = {8000, 44100, 48000, 96000};
    const int frames[] = {1, 17, 64, 512};
    test_noise_failures();
    test_pink_noise_failures();
    test_brown_noise_failures();

    return 0;
}
