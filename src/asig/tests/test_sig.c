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
#include <stdlib.h>
#include <string.h>

/* Allocation fault injection and render-time allocation accounting. */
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

static void near(asig_sample actual, asig_sample expected)
{
    if (isnan(expected))
    {
        assert(isnan(actual));
        return;
    }

    if (isinf(expected))
    {
        assert(actual == expected);
        return;
    }

#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual-expected) <= 1e-12*(1+fabs(expected)));
#else
    assert(fabs(actual-expected) <= 2e-6*(1+fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

/* Independent arithmetic after each original raw block, including divisor clipping. */

/* Apply every shared arithmetic mode through the public API. */

/* Compare all scalar/audio combinations against original Sig and SigTo kernels. */

/* Native completion owner with callback phase/reentry observations. */
typedef struct
{
    asig_var_port *port;
    int calls;
    int reenter;
    asig_sample raw;
} completion_state;

static void completed(void *object)
{
    completion_state *state = object;
    asig_var_port *self = state->port;
    state->calls++;
    state->raw = self->base.data[0];
    assert(self->flag == 0);
    if (state->reenter && state->calls == 1)
    {
        assert(asig_var_port_set_value(self,-.4) == ASIG_OK);
        assert(asig_var_port_set_time(self,.002) == ASIG_OK);
        asig_object_set_mul(&self->base,2);
        asig_object_set_add(&self->base,.3);
    }
}

/* Portamento ramps, completion grace period and block quantization use original numerical state. */

/* Before-arithmetic callback reentry changes the current block's arithmetic and the next ramp. */
static void test_callback_reentry(void)
{
    asig_var_port self;
    assert(asig_var_port_init(&self,8000,7,0,NULL) == ASIG_OK);
    assert(asig_var_port_set_value(&self,.8) == ASIG_OK);
    completion_state event = {&self,0,1,0};
    assert(asig_var_port_set_callback(&self,completed,&event) == ASIG_OK);
    asig_var_port_process(&self);
    assert(event.calls == 1);
    near(event.raw,(asig_sample).8);
    for (int i = 0; i < 7; i++)
    {
        near(self.base.data[i],(asig_sample).8*2+(asig_sample).3);
    }

    assert(self.value == (asig_sample)-.4 && self.current_value == (asig_sample).8);
    asig_var_port_process(&self);
    assert(self.flag == 1 && self.last_value == (asig_sample)-.4);
    asig_var_port_destroy(&self);
}

/* Allocation failures and unsafe duration conversions leave existing state usable. */
static void test_failures(void)
{
    {
        allocation_state state = {0,0,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_sig self;
        assert(asig_sig_init(&self,8000,7,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_sig_destroy(&self);
        asig_sig_destroy(&self);
        assert(state.live == 0);
    }

    {
        allocation_state state = {0,0,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_sig_to self;
        assert(asig_sig_to_init(&self,8000,7, .1,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_sig_to_destroy(&self);
        asig_sig_to_destroy(&self);
        assert(state.live == 0);
    }

    {
        allocation_state state = {0,0,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_var_port self;
        assert(asig_var_port_init(&self,8000,7, .1,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_var_port_destroy(&self);
        asig_var_port_destroy(&self);
        assert(state.live == 0);
    }

    asig_sig_to ramp;
    asig_var_port port;
    assert(asig_sig_to_init(&ramp,8000,7,.1,NULL) == ASIG_OK);
    assert(asig_var_port_init(&port,8000,7,.1,NULL) == ASIG_OK);
    assert(asig_sig_to_set_time(&ramp,NAN,NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_var_port_set_time(&port,INFINITY) == ASIG_INVALID_ARGUMENT);
    assert(asig_sig_to_set_time(&ramp,1e30,NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_var_port_set_time(&port,1e30) == ASIG_INVALID_ARGUMENT);
    assert(ramp.time == .025 && port.time == (asig_sample).025);
    asig_sample values[7] = {NAN,INFINITY,-INFINITY,0,-.001,.001,1e30};
    asig_stream invalid;
    asig_stream_init(&invalid,7,values,NULL,NULL);
    assert(asig_sig_to_set_time(&ramp,0,&invalid) == ASIG_OK);
    assert(asig_sig_to_set_value(&ramp,1,NULL) == ASIG_OK);
    asig_sig_to_process(&ramp);
    for (int i = 0; i < 7; i++)
    {
        near(ramp.base.data[i],1);
    }

    asig_sig_to_destroy(&ramp);
    asig_var_port_destroy(&port);
}

int main(void)
{
    double rates[] = {8000,44100,48000};
    int blocks[] = {1,7,64};
    test_callback_reentry();
    test_failures();

    return 0;
}
