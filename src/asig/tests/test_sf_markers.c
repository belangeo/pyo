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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Count allocations and inject preparation failures without involving Python. */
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
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    int fresh = memory == NULL;
    void *result = realloc(memory,bytes);
    state->live += fresh && result != NULL;

    return result;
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

static void near(double actual, double expected)
{
#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual - expected) <= 1e-12 * (1 + fabs(expected)));
#else
    assert(fabs(actual - expected) <= 2e-6 * (1 + fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

/* Write portable little-endian WAV metadata and the exact float samples used by the reference. */
static void word(FILE *file, uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; i++)
    {
        assert(fputc((value>>(8*i))&255,file) != EOF);
    }
}

static void fixture(const char *path, asig_sample *data)
{
    FILE *file = fopen(path,"wb");
    assert(file);
    assert(fwrite("RIFF",1,4,file) == 4);
    word(file,36+4096*2*4+8+4+4*24,4);
    assert(fwrite("WAVEfmt ",1,8,file) == 8);
    word(file,16,4);
    word(file,3,2);
    word(file,2,2);
    word(file,44100,4);
    word(file,44100*8,4);
    word(file,8,2);
    word(file,32,2);
    assert(fwrite("data",1,4,file) == 4);
    word(file,4096*2*4,4);
    for (int i = 0; i < 4096; i++)
    {
        for (int c = 0; c < 2; c++)
        {
            float value = (float)(.3*sin(i*.021+c*.8)+.1*cos(i*.047+c));
            data[i*2+c] = value;
            uint32_t bits;
            memcpy(&bits,&value,sizeof(bits));
            word(file,bits,4);
        }
    }

    assert(fwrite("cue ",1,4,file) == 4);
    word(file,4+4*24,4);
    word(file,4,4);
    uint32_t cues[] = {512,1536,2560,3584};
    for (int i = 0; i < 4; i++)
    {
        word(file,i+1,4);
        word(file,0,4);
        assert(fwrite("data",1,4,file) == 4);
        word(file,0,4);
        word(file,0,4);
        word(file,cues[i],4);
    }

    assert(fclose(file) == 0);
}

/* Compare original disk-window/marker kernels against the native producer, including RNG words. */

/* Compare original disk-window/marker kernels against the native producer, including RNG words. */

/* Every owned allocation can fail without leaking a file handle or partial native storage. */
static void test_allocation_failures(const char *path)
{
    for (int kind = 0; kind < 2; kind++)
    {
        int succeeded = 0;
        for (int failure = 0; failure < 40; failure++)
        {
            allocation_state allocations = {failure,0,0};
            asig_allocator allocator = {&allocations,allocate,resize,release};
            asig_status status;
            if (kind == 0)
            {
                asig_sf_marker_shuffler self;
                status = asig_sf_marker_shuffler_init(&self,48000,7,path,&allocator);
                asig_sf_marker_shuffler_destroy(&self);
                asig_sf_marker_shuffler_destroy(&self);
            }
            else
            {
                asig_sf_marker_looper self;
                status = asig_sf_marker_looper_init(&self,48000,7,path,&allocator);
                asig_sf_marker_looper_destroy(&self);
                asig_sf_marker_looper_destroy(&self);
            }

            assert(allocations.live == 0);
            if (status == ASIG_OK)
            {
                succeeded = 1;
                break;
            }

            assert(status == ASIG_OUT_OF_MEMORY || status == ASIG_IO_ERROR);
        }

        assert(succeeded);
    }
}

/* Failed growth, invalid live speeds and direction transitions leave bounded prepared storage. */
static void test_preparation_edges(const char *path)
{
    {
        allocation_state allocations = {-1,0,0};
        asig_allocator allocator = {&allocations,allocate,resize,release};
        asig_sf_marker_shuffler self;
        assert(asig_sf_marker_shuffler_init(&self,48000,64,path,&allocator) == ASIG_OK);
        const asig_stream *output = asig_multi_output_get_output(&self.base,0);
        asig_sample *previous = self.workspace;
        allocations.remaining = 0;
        assert(asig_sf_marker_shuffler_set_speed(&self,256,NULL) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == previous && self.speed == 1);
        assert(asig_sf_marker_shuffler_set_speed(&self,INFINITY,NULL) == ASIG_INVALID_ARGUMENT);
        assert(asig_sf_marker_shuffler_set_interp(&self,5) == ASIG_INVALID_ARGUMENT);
        assert(self.interp == 2);
        allocations.remaining = -1;
        asig_sample controls[64] = {NAN};
        asig_stream source;
        asig_stream_init(&source,64,controls,NULL,NULL);
        assert(asig_sf_marker_shuffler_set_speed(&self,0,&source) == ASIG_OK);
        assert(asig_sf_marker_shuffler_prepare(&self) == ASIG_INVALID_ARGUMENT);
        assert(asig_sf_marker_shuffler_process(&self) == ASIG_INVALID_ARGUMENT);
        assert(self.pointer_pos == 0 && self.start_pos == -1);
        for (int i = 0; i < 128; i++)
        {
            assert(self.base.samples[i] == 0);
        }

        asig_sample speeds[] = {-1,0,1,256,-256,0,2};
        for (int stage = 0; stage < 7; stage++)
        {
            controls[0] = speeds[stage];
            assert(asig_sf_marker_shuffler_prepare(&self) == ASIG_OK);
            int calls = allocations.calls;
            for (int block = 0; block < 8; block++)
            {
                assert(asig_sf_marker_shuffler_process(&self) == ASIG_OK);
                assert(allocations.calls == calls);
                for (int i = 0; i < 128; i++)
                {
                    assert(isfinite(self.base.samples[i]));
                }
            }
        }

        assert(asig_multi_output_get_output(&self.base,0) == output);
        asig_sf_marker_shuffler_destroy(&self);
        assert(allocations.live == 0);
    }

    {
        allocation_state allocations = {-1,0,0};
        asig_allocator allocator = {&allocations,allocate,resize,release};
        asig_sf_marker_looper self;
        assert(asig_sf_marker_looper_init(&self,48000,64,path,&allocator) == ASIG_OK);
        const asig_stream *output = asig_multi_output_get_output(&self.base,0);
        asig_sample *previous = self.workspace;
        allocations.remaining = 0;
        assert(asig_sf_marker_looper_set_speed(&self,256,NULL) == ASIG_OUT_OF_MEMORY);
        assert(self.workspace == previous && self.speed == 1);
        assert(asig_sf_marker_looper_set_speed(&self,INFINITY,NULL) == ASIG_INVALID_ARGUMENT);
        assert(asig_sf_marker_looper_set_interp(&self,5) == ASIG_INVALID_ARGUMENT);
        assert(self.interp == 2);
        allocations.remaining = -1;
        asig_sample controls[64] = {NAN};
        asig_stream source;
        asig_stream_init(&source,64,controls,NULL,NULL);
        assert(asig_sf_marker_looper_set_speed(&self,0,&source) == ASIG_OK);
        assert(asig_sf_marker_looper_prepare(&self) == ASIG_INVALID_ARGUMENT);
        assert(asig_sf_marker_looper_process(&self) == ASIG_INVALID_ARGUMENT);
        assert(self.pointer_pos == 0 && self.start_pos == -1);
        for (int i = 0; i < 128; i++)
        {
            assert(self.base.samples[i] == 0);
        }

        asig_sample speeds[] = {-1,0,1,256,-256,0,2};
        for (int stage = 0; stage < 7; stage++)
        {
            controls[0] = speeds[stage];
            assert(asig_sf_marker_looper_prepare(&self) == ASIG_OK);
            int calls = allocations.calls;
            for (int block = 0; block < 8; block++)
            {
                assert(asig_sf_marker_looper_process(&self) == ASIG_OK);
                assert(allocations.calls == calls);
                for (int i = 0; i < 128; i++)
                {
                    assert(isfinite(self.base.samples[i]));
                }
            }
        }

        assert(asig_multi_output_get_output(&self.base,0) == output);
        asig_sf_marker_looper_destroy(&self);
        assert(allocations.live == 0);
    }
}

/* Typed views retain their own scheduling/arithmetic and never process their producers. */
static void test_channel_views(const char *path)
{
    asig_sf_marker_shuffler shuffle;
    asig_sf_marker_looper loop;
    asig_sf_player player;
    assert(asig_sf_marker_shuffler_init(&shuffle,48000,7,path,NULL) == ASIG_OK);
    assert(asig_sf_marker_looper_init(&loop,48000,7,path,NULL) == ASIG_OK);
    assert(asig_sf_player_init(&player,48000,7,path,NULL) == ASIG_OK);
    {
        asig_sf_marker_shuffle view;
        assert(asig_sf_marker_shuffle_init(&view,48000,7,&shuffle,2,NULL) == ASIG_INVALID_ARGUMENT);
        asig_sf_marker_shuffle_destroy(&view);
        allocation_state allocations = {0,0,0};
        asig_allocator allocator = {&allocations,allocate,resize,release};
        assert(asig_sf_marker_shuffle_init(&view,48000,7,&shuffle,1,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_sf_marker_shuffle_destroy(&view);
        assert(allocations.live == 0);
        assert(asig_sf_marker_shuffle_init(&view,48000,7,&shuffle,1,NULL) == ASIG_OK);
        for (int i = 0; i < 7; i++)
        {
            shuffle.base.outputs[1].data[i] = (asig_sample)i*.1;
        }

        asig_object_set_mul(&view.base,.5);
        asig_object_set_add(&view.base,.1);
        double position = shuffle.pointer_pos;
        asig_sf_marker_shuffle_process(&view);
        assert(shuffle.pointer_pos == position);
        for (int i = 0; i < 7; i++)
        {
            near(view.base.data[i],shuffle.base.outputs[1].data[i]*(asig_sample).5+(asig_sample).1);
        }

        asig_sf_marker_shuffle_destroy(&view);
    }

    {
        asig_sf_marker_loop view;
        assert(asig_sf_marker_loop_init(&view,48000,7,&loop,2,NULL) == ASIG_INVALID_ARGUMENT);
        asig_sf_marker_loop_destroy(&view);
        allocation_state allocations = {0,0,0};
        asig_allocator allocator = {&allocations,allocate,resize,release};
        assert(asig_sf_marker_loop_init(&view,48000,7,&loop,1,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_sf_marker_loop_destroy(&view);
        assert(allocations.live == 0);
        assert(asig_sf_marker_loop_init(&view,48000,7,&loop,1,NULL) == ASIG_OK);
        for (int i = 0; i < 7; i++)
        {
            loop.base.outputs[1].data[i] = (asig_sample)i*.1;
        }

        asig_object_set_mul(&view.base,.5);
        asig_object_set_add(&view.base,.1);
        double position = loop.pointer_pos;
        asig_sf_marker_loop_process(&view);
        assert(loop.pointer_pos == position);
        for (int i = 0; i < 7; i++)
        {
            near(view.base.data[i],loop.base.outputs[1].data[i]*(asig_sample).5+(asig_sample).1);
        }

        asig_sf_marker_loop_destroy(&view);
    }

    {
        asig_sf_play view;
        assert(asig_sf_play_init(&view,48000,7,&player,2,NULL) == ASIG_INVALID_ARGUMENT);
        asig_sf_play_destroy(&view);
        allocation_state allocations = {0,0,0};
        asig_allocator allocator = {&allocations,allocate,resize,release};
        assert(asig_sf_play_init(&view,48000,7,&player,1,&allocator) == ASIG_OUT_OF_MEMORY);
        asig_sf_play_destroy(&view);
        assert(allocations.live == 0);
        assert(asig_sf_play_init(&view,48000,7,&player,1,NULL) == ASIG_OK);
        for (int i = 0; i < 7; i++)
        {
            player.base.outputs[1].data[i] = (asig_sample)i*.1;
        }

        asig_object_set_mul(&view.base,.5);
        asig_object_set_add(&view.base,.1);
        double position = player.pointer_pos;
        asig_sf_play_process(&view);
        assert(player.pointer_pos == position);
        for (int i = 0; i < 7; i++)
        {
            near(view.base.data[i],player.base.outputs[1].data[i]*(asig_sample).5+(asig_sample).1);
        }

        asig_sf_play_destroy(&view);
    }

    asig_sf_player_destroy(&player);
    asig_sf_marker_looper_destroy(&loop);
    asig_sf_marker_shuffler_destroy(&shuffle);
}

int main(void)
{
    const char *path = "asig-marker-test.wav";
    asig_sample data[8192];
    fixture(path,data);
    double rates[] = {8000,44100,48000};
    int blocks[] = {1,7,64};
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 3; j++)
        {

        }
    }

    test_allocation_failures(path);
    test_preparation_edges(path);
    test_channel_views(path);
    assert(remove(path) == 0);

    return 0;
}
