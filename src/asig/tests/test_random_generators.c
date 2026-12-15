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

#include "asig.h"

#include <assert.h>
#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Count rendering allocations and inject allocation failures during preparation. */
typedef struct
{
    int calls;
    int remaining;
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

    return realloc(memory,bytes);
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

/* Compare every control mode and distribution against the original kernels. */

/* Compare every control mode and distribution against the original kernels. */

/* Compare every control mode and distribution against the original kernels. */

/* Compare every control mode and distribution against the original kernels. */

/* Compare every control mode and distribution against the original kernels. */

/* Compare every control mode and distribution against the original kernels. */

/* Compare every control mode and distribution against the original kernels. */

/* Compare every control mode and distribution against the original kernels. */

/* Compare every control mode and distribution against the original kernels. */

/* Compare every control mode and distribution against the original kernels. */

/* Every constructor unwinds partial storage and preserves a shared RNG word on failure. */
static void test_failed_constructors(void)
{
    {
        for (int failure = 0; failure < 1; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_randi self;
            uint32_t state = 23;
            assert(asig_randi_init(&self,8000,7, &state, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_randi_destroy(&self);
            asig_randi_destroy(&self);
            assert(allocations.live == 0);
        }
    }

    {
        for (int failure = 0; failure < 1; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_randh self;
            uint32_t state = 23;
            assert(asig_randh_init(&self,8000,7, &state, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_randh_destroy(&self);
            asig_randh_destroy(&self);
            assert(allocations.live == 0);
        }
    }

    {
        asig_sample choices[] = {1,2};
        for (int failure = 0; failure < 2; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_choice self;
            uint32_t state = 23;
            assert(asig_choice_init(&self,8000,7, choices, 2, &state, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_choice_destroy(&self);
            asig_choice_destroy(&self);
            assert(allocations.live == 0);
        }
    }

    {
        for (int failure = 0; failure < 1; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_rand_int self;
            uint32_t state = 23;
            assert(asig_rand_int_init(&self,8000,7, &state, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_rand_int_destroy(&self);
            asig_rand_int_destroy(&self);
            assert(allocations.live == 0);
        }
    }

    {
        for (int failure = 0; failure < 1; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_rand_dur self;
            uint32_t state = 23;
            assert(asig_rand_dur_init(&self,8000,7, &state, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_rand_dur_destroy(&self);
            asig_rand_dur_destroy(&self);
            assert(allocations.live == 0);
        }
    }

    {
        for (int failure = 0; failure < 1; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_xnoise self;
            uint32_t state = 23;
            assert(asig_xnoise_init(&self,8000,7, &state, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_xnoise_destroy(&self);
            asig_xnoise_destroy(&self);
            assert(allocations.live == 0);
        }
    }

    {
        for (int failure = 0; failure < 1; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_xnoise_midi self;
            uint32_t state = 23;
            assert(asig_xnoise_midi_init(&self,8000,7, &state, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_xnoise_midi_destroy(&self);
            asig_xnoise_midi_destroy(&self);
            assert(allocations.live == 0);
        }
    }

    {
        for (int failure = 0; failure < 1; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_xnoise_dur self;
            uint32_t state = 23;
            assert(asig_xnoise_dur_init(&self,8000,7, &state, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_xnoise_dur_destroy(&self);
            asig_xnoise_dur_destroy(&self);
            assert(allocations.live == 0);
        }
    }

    {
        for (int failure = 0; failure < 3; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_urn self;
            uint32_t state = 23;
            assert(asig_urn_init(&self,8000,7, 7, &state, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_urn_destroy(&self);
            asig_urn_destroy(&self);
            assert(allocations.live == 0);
        }
    }

    {
        for (int failure = 0; failure < 1; failure++)
        {
            allocation_state allocations = {0,failure,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_logi_map self;
            uint32_t state = 23;
            assert(asig_logi_map_init(&self,8000,7, .5, &allocator) == ASIG_OUT_OF_MEMORY);
            assert(state == 23);
            asig_logi_map_destroy(&self);
            asig_logi_map_destroy(&self);
            assert(allocations.live == 0);
        }
    }
}

/* Failed pool replacements are atomic and the float RNG endpoint cannot index past Choice. */
static void test_pool_edges(void)
{
    allocation_state allocations = {0,-1,0};
    asig_allocator allocator = {&allocations,allocate,resize,release};
    asig_sample values[] = {3,7};
    uint32_t state = 23;
    asig_choice choice;
    asig_urn urn;
    assert(asig_choice_init(&choice,8000,7,values,2,&state,&allocator) == ASIG_OK);
    assert(asig_urn_init(&urn,8000,7,3,&state,&allocator) == ASIG_OK);
    asig_sample *previous = choice.choice;
    int *pool = urn.list;
    const asig_stream *trigger = asig_urn_get_trigger(&urn);
    allocations.remaining = 0;
    assert(asig_choice_set_choice(&choice,values,2) == ASIG_OUT_OF_MEMORY);
    assert(choice.choice == previous);
    allocations.remaining = 0;
    assert(asig_urn_set_max(&urn,9) == ASIG_OUT_OF_MEMORY);
    assert(urn.list == pool && urn.max == 3);
    assert(asig_choice_set_choice(&choice,values,0) == ASIG_INVALID_ARGUMENT);
    assert(asig_choice_set_choice(&choice,NULL,2) == ASIG_INVALID_ARGUMENT);
    assert(asig_urn_set_max(&urn,1) == ASIG_INVALID_ARGUMENT);
    assert(asig_urn_set_max(&urn,0) == ASIG_INVALID_ARGUMENT);
    allocations.remaining = -1;
    assert(asig_urn_set_max(&urn,2) == ASIG_OK);
    assert(asig_urn_get_trigger(&urn) == trigger);
    assert(asig_choice_set_freq(&choice,8000,NULL) == ASIG_OK);
    /* Inverse of the RNG multiplier yields UINT32_MAX on the first draw. */
    state = UINT32_C(672489051);
    uint32_t endpoint = state;
    asig_sample uniform = asig_random_uniform(&endpoint);
    assert(endpoint == UINT32_MAX-1);
#ifndef ASIG_USE_DOUBLE
    assert(uniform == 1);
#endif // ASIG_USE_DOUBLE
    asig_choice_process(&choice);
    assert(state != 0);
    assert(choice.base.data[0] == (uniform >= .5 ? 7 : 3));
    asig_urn_destroy(&urn);
    asig_choice_destroy(&choice);
    assert(allocations.live == 0);
}

/* Extreme live distribution controls must not cause invalid integer conversions or zero moduli. */
static void test_distribution_edges(void)
{
    asig_xnoise self;
    uint32_t state = 123;
    asig_sample extremes[7] = {NAN,INFINITY,-INFINITY,0,1e20,-1e20,.4};
    asig_stream source;
    asig_stream_init(&source,7,extremes,NULL,NULL);
    assert(asig_xnoise_init(&self,8000,7,&state,NULL) == ASIG_OK);
    assert(asig_xnoise_set_freq(&self,8000,NULL) == ASIG_OK);
    assert(asig_xnoise_set_x1(&self,0,&source) == ASIG_OK);
    assert(asig_xnoise_set_x2(&self,0,&source) == ASIG_OK);
    for (int type = 10; type <= 12; type++)
    {
        assert(asig_xnoise_set_type(&self,type) == ASIG_OK);
        for (int block = 0; block < 32; block++)
        {
            asig_xnoise_process(&self);
        }
    }

    assert(asig_xnoise_set_type(&self,13) == ASIG_INVALID_ARGUMENT);
    assert(asig_xnoise_set_x1(&self,NAN,NULL) == ASIG_INVALID_ARGUMENT);
    asig_xnoise_destroy(&self);
    asig_xnoise_midi midi;
    assert(asig_xnoise_midi_init(&midi,8000,7,NULL,NULL) == ASIG_OK);
    assert(midi.central_key == 64);
    assert(asig_xnoise_midi_set_range(&midi,0,127) == ASIG_OK);
    assert(midi.central_key == 63);
    assert(asig_xnoise_midi_set_range(&midi,INT_MIN,INT_MAX) == ASIG_INVALID_ARGUMENT);
    assert(midi.central_key == 63);
    assert(asig_xnoise_midi_set_scale(&midi,3) == ASIG_INVALID_ARGUMENT);
    asig_xnoise_midi_destroy(&midi);
}

int main(void)
{
    int frames[] = {1,7,64};
    test_failed_constructors();
    test_pool_edges();
    test_distribution_edges();

    return 0;
}
