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

/* Count every asig-owned allocation and inject failure at any individual call. */
typedef struct
{
    int calls;
    int fail_at;
    int live;
} allocation_state;

static void *allocate(void *context, size_t size)
{
    allocation_state *state = context;
    if (state->calls++ == state->fail_at)
    {
        return NULL;
    }

    void *result = malloc(size);
    if (result)
    {
        state->live++;
    }

    return result;
}

static void *resize(void *context, void *pointer, size_t size)
{
    allocation_state *state = context;
    if (state->calls++ == state->fail_at)
    {
        return NULL;
    }

    int had_pointer = pointer != NULL;
    void *result = realloc(pointer,size);
    if (result && !had_pointer)
    {
        state->live++;
    }

    return result;
}

static void release(void *context, void *pointer)
{
    allocation_state *state = context;
    if (pointer)
    {
        state->live--;
        free(pointer);
    }
}

/* Deterministic host-published frames, independent of FFT analysis or synthesis. */
static void fill_input(asig_pv_object *self, int block)
{
    int hop = self->pv.size/self->pv.overlaps;
    for (int i = 0; i < self->bufsize; i++)
    {
        self->pv.count[i] = self->pv.size-hop+(block*self->bufsize+i)%hop;
    }

    for (int row = 0; row < self->pv.overlaps; row++)
    {
        for (int k = 0; k < self->pv.size/2; k++)
        {
            self->pv.magn[row][k] = (asig_sample)(.01*(k+1)+.002*sin(block*.17+row));
            self->pv.freq[row][k] = (asig_sample)(k*self->sr/self->pv.size+3+sin(row+block*.03));
        }
    }

    self->pv.valid = 1;
}

static void test_pv_add_synth_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 1; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_add_synth self;
        assert(asig_pv_add_synth_init(&self,8000,7,&input.pv,5,1,2,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_sample *old_output = self.base.data;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_add_synth_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.data == old_output);
        assert(asig_pv_add_synth_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_add_synth_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_add_synth_process(&self) == ASIG_OK);
        asig_pv_add_synth_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_transpose_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 3; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_transpose self;
        assert(asig_pv_transpose_init(&self,8000,7,&input.pv,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_transpose_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_transpose_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_transpose_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_transpose_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_transpose_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_gate_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 3; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_gate self;
        assert(asig_pv_gate_init(&self,8000,7,&input.pv,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_gate_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_gate_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_gate_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_gate_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_gate_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_cross_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 3; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_cross self;
        assert(asig_pv_cross_init(&self,8000,7,&input.pv,&second.pv,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_cross_prepare_input(&self,&input.pv,&second.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_cross_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_cross_prepare_input(&self,&input.pv,&second.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_cross_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_cross_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_mult_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 3; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_mult self;
        assert(asig_pv_mult_init(&self,8000,7,&input.pv,&second.pv,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_mult_prepare_input(&self,&input.pv,&second.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_mult_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_mult_prepare_input(&self,&input.pv,&second.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_mult_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_mult_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_morph_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 3; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_morph self;
        assert(asig_pv_morph_init(&self,8000,7,&input.pv,&second.pv,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_morph_prepare_input(&self,&input.pv,&second.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_morph_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_morph_prepare_input(&self,&input.pv,&second.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_morph_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_morph_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_filter_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 3; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_filter self;
        assert(asig_pv_filter_init(&self,8000,7,&input.pv,&table,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_filter_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_filter_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_filter_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_filter_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_filter_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_delay_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 5; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_delay self;
        assert(asig_pv_delay_init(&self,8000,7,&input.pv,&table,&table,.01,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_delay_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_delay_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_delay_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_delay_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_delay_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_buffer_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 5; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_buffer self;
        assert(asig_pv_buffer_init(&self,8000,7,&input.pv,&control,.01,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_buffer_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_buffer_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_buffer_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_buffer_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_buffer_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_shift_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 3; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_shift self;
        assert(asig_pv_shift_init(&self,8000,7,&input.pv,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_shift_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_shift_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_shift_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_shift_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_shift_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_amp_mod_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 4; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_amp_mod self;
        assert(asig_pv_amp_mod_init(&self,8000,7,&input.pv,0,&random_state,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_amp_mod_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_amp_mod_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_amp_mod_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_amp_mod_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_amp_mod_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_freq_mod_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 4; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_freq_mod self;
        assert(asig_pv_freq_mod_init(&self,8000,7,&input.pv,0,&random_state,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_freq_mod_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_freq_mod_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_freq_mod_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_freq_mod_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_freq_mod_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_buf_loops_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 5; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_buf_loops self;
        assert(asig_pv_buf_loops_init(&self,8000,7,&input.pv,.01,&random_state,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_buf_loops_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_buf_loops_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_buf_loops_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_buf_loops_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_buf_loops_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_buf_tab_loops_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 5; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_buf_tab_loops self;
        assert(asig_pv_buf_tab_loops_init(&self,8000,7,&input.pv,&table,.01,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_buf_tab_loops_prepare_input(&self,&input.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_buf_tab_loops_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_buf_tab_loops_prepare_input(&self,&input.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_buf_tab_loops_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_buf_tab_loops_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_pv_mix_resize_failures(void)
{
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample table_data[18];
    for (int i = 0; i < 18; i++)
    {
        table_data[i] = .3;
    }

    asig_table table = {table_data,17,8000,0,0};
    asig_stream control;
    asig_stream_init(&control,7,table_data,NULL,NULL);
    uint32_t random_state = 1;
    (void)table;
    (void)control;
    (void)random_state;
    for (int fail = 0; fail < 3; fail++)
    {
        assert(asig_pv_object_resize(&input,32,4) == ASIG_OK);
        assert(asig_pv_object_resize(&second,32,4) == ASIG_OK);
        allocation_state state = {0,-1,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_pv_mix self;
        assert(asig_pv_mix_init(&self,8000,7,&input.pv,&second.pv,&allocator) == ASIG_OK);
        asig_sample *old_workspace = self.workspace;
        asig_pv_stream *descriptor = &self.base.pv;
        asig_sample *old_output = self.base.samples;
        int old_live = state.live;
        assert(asig_pv_object_resize(&input,64,8) == ASIG_OK);
        assert(asig_pv_object_resize(&second,64,8) == ASIG_OK);
        state.fail_at = state.calls+fail;
        assert(asig_pv_mix_prepare_input(&self,&input.pv,&second.pv) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == old_workspace && self.size == 32 && self.olaps == 4);
        assert(state.live == old_live);
        assert(self.base.samples == old_output && &self.base.pv == descriptor && !descriptor->valid);
        assert(asig_pv_mix_process(&self) == ASIG_INVALID_ARGUMENT);
        state.fail_at = -1;
        assert(asig_pv_mix_prepare_input(&self,&input.pv,&second.pv) == ASIG_OK);
        assert(self.size == 64 && self.olaps == 8);
        assert(asig_pv_mix_process(&self) == ASIG_OK);
        assert(&self.base.pv == descriptor && descriptor->valid);
        asig_pv_mix_destroy(&self);
        assert(state.live == 0);
    }

    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
}

static void test_index_and_wrap_safety(void)
{
    asig_pv_object input;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    fill_input(&input,1);
    for (int i = 0; i < 7; i++)
    {
        input.pv.count[i] = 31;
    }

    asig_sample indices[7] = {1,-1,NAN,INFINITY,.5,0,.9999999f};
    asig_stream index;
    asig_stream_init(&index,7,indices,NULL,NULL);
    asig_sample invalid_table_data[18];
    for (int i = 0; i < 18; i++)
    {
        invalid_table_data[i] = NAN;
    }

    asig_table table = {invalid_table_data,17,8000,0,0};
    asig_pv_buffer buffer;
    asig_pv_delay delay;
    asig_pv_transpose transpose;
    asig_pv_shift shift;
    asig_pv_amp_mod amplitude;
    asig_pv_freq_mod frequency;
    asig_pv_buf_tab_loops loops;
    assert(asig_pv_buffer_init(&buffer,8000,7,&input.pv,&index,.005,NULL) == ASIG_OK);
    assert(asig_pv_delay_init(&delay,8000,7,&input.pv,&table,&table,.005,NULL) == ASIG_OK);
    assert(asig_pv_transpose_init(&transpose,8000,7,&input.pv,NULL) == ASIG_OK);
    assert(asig_pv_shift_init(&shift,8000,7,&input.pv,NULL) == ASIG_OK);
    assert(asig_pv_amp_mod_init(&amplitude,8000,7,&input.pv,0,NULL,NULL) == ASIG_OK);
    assert(asig_pv_freq_mod_init(&frequency,8000,7,&input.pv,0,NULL,NULL) == ASIG_OK);
    assert(asig_pv_buf_tab_loops_init(&loops,8000,7,&input.pv,&table,.005,NULL) == ASIG_OK);
    assert(asig_pv_transpose_set_transpo(&transpose,-1,NULL) == ASIG_OK);
    assert(asig_pv_shift_set_shift(&shift,1e30,NULL) == ASIG_OK);
    assert(asig_pv_amp_mod_set_basefreq(&amplitude,1e30,NULL) == ASIG_OK);
    assert(asig_pv_amp_mod_set_spread(&amplitude,1e30,NULL) == ASIG_OK);
    assert(asig_pv_freq_mod_set_depth(&frequency,0,&index) == ASIG_OK);
    assert(asig_pv_delay_set_mode(&delay,1) == ASIG_OK);
    for (int block = 0; block < 5; block++)
    {
        assert(asig_pv_buffer_process(&buffer) == ASIG_OK);
        assert(asig_pv_delay_process(&delay) == ASIG_OK);
        assert(asig_pv_transpose_process(&transpose) == ASIG_OK);
        assert(asig_pv_shift_process(&shift) == ASIG_OK);
        assert(asig_pv_amp_mod_process(&amplitude) == ASIG_OK);
        assert(asig_pv_freq_mod_process(&frequency) == ASIG_OK);
        assert(asig_pv_buf_tab_loops_process(&loops) == ASIG_OK);
    }

    asig_sample *previous = buffer.workspace;
    assert(asig_pv_buffer_set_length(&buffer,0) == ASIG_INVALID_ARGUMENT);
    assert(asig_pv_buffer_set_length(&buffer,1e100) == ASIG_INVALID_ARGUMENT);
    assert(buffer.workspace == previous);
    asig_pv_buffer_destroy(&buffer);
    asig_pv_delay_destroy(&delay);
    asig_pv_transpose_destroy(&transpose);
    asig_pv_shift_destroy(&shift);
    asig_pv_amp_mod_destroy(&amplitude);
    asig_pv_freq_mod_destroy(&frequency);
    asig_pv_buf_tab_loops_destroy(&loops);
    asig_pv_object_destroy(&input);
}

static void test_control_update_rollback(void)
{
    asig_pv_object input;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    asig_sample values[7] = {0};
    asig_stream index;
    asig_stream_init(&index,7,values,NULL,NULL);
    allocation_state state = {0,-1,0};
    asig_allocator allocator = {&state,allocate,resize,release};
    asig_pv_buffer buffer;
    assert(asig_pv_buffer_init(&buffer,8000,7,&input.pv,&index,.01,&allocator) == ASIG_OK);
    asig_sample *previous = buffer.workspace;
    asig_sample duration = buffer.length;
    int live = state.live;
    state.fail_at = state.calls;
    assert(asig_pv_buffer_set_length(&buffer,.02) == ASIG_OUT_OF_MEMORY);
    assert(buffer.workspace == previous && buffer.length == duration && buffer.base.pv.valid);
    assert(state.live == live);
    asig_pv_buffer_destroy(&buffer);
    assert(state.live == 0);
    state.fail_at = -1;
    asig_pv_add_synth synth;
    assert(asig_pv_add_synth_init(&synth,8000,7,&input.pv,5,1,2,&allocator) == ASIG_OK);
    previous = synth.workspace;
    live = state.live;
    synth.base.data[0] = .25;
    state.fail_at = state.calls;
    assert(asig_pv_add_synth_set_partials(&synth,3,0,1) == ASIG_OUT_OF_MEMORY);
    assert(synth.workspace == previous && synth.num == 5 && synth.first == 1 && synth.inc == 2);
    assert(synth.base.data[0] == .25 && state.live == live);
    asig_pv_add_synth_destroy(&synth);
    assert(state.live == 0);
    asig_pv_object_destroy(&input);
}

int main(void)
{
    int sizes[] = {32,64,32};
    int overlaps[] = {4,8,4};
    int frames[] = {1,7,64};
    test_pv_add_synth_resize_failures();
    test_pv_transpose_resize_failures();
    test_pv_gate_resize_failures();
    test_pv_cross_resize_failures();
    test_pv_mult_resize_failures();
    test_pv_morph_resize_failures();
    test_pv_filter_resize_failures();
    test_pv_delay_resize_failures();
    test_pv_buffer_resize_failures();
    test_pv_shift_resize_failures();
    test_pv_amp_mod_resize_failures();
    test_pv_freq_mod_resize_failures();
    test_pv_buf_loops_resize_failures();
    test_pv_buf_tab_loops_resize_failures();
    test_pv_mix_resize_failures();

    test_index_and_wrap_safety();
    test_control_update_rollback();

    return 0;
}
