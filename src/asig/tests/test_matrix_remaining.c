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
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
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

static void near(asig_sample actual, asig_sample expected)
{
#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual - expected) <= 1e-12 * (1 + fabs(expected)));
#else
    assert(fabs(actual - expected) <= 2e-6 * (1 + fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

static void initialize(asig_new_matrix *self, int width, int height, int seed)
{
    assert(asig_new_matrix_init(self, width, height, NULL) == ASIG_OK);
    for (int row = 0; row <= height; row++)
    {
        for (int column = 0; column <= width; column++)
        {
            self->matrix.data[row][column] = (asig_sample)(seed + row * 7 + column) / 31;
        }
    }

    self->matrix.x_pointer = width - 1;
    self->matrix.y_pointer = height - 1;
}

static void test_failures_and_live_resize(void)
{
    asig_new_matrix owners[3];

    for (int i = 0; i < 3; i++)
    {
        initialize(&owners[i], 2, 1, i);
    }

    asig_sample samples[64] = {0};
    asig_stream input;
    asig_stream_init(&input, 64, samples, NULL, NULL);
    const asig_matrix *sources[] = {&owners[0].matrix, &owners[1].matrix};
    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    for (int failure = 0; failure < 4; failure++)
    {
        state.remaining = failure;
        asig_matrix_rec_loop loop;
        asig_status status = asig_matrix_rec_loop_init(&loop, 8000, 64, &owners[2].matrix, &input, &allocator);
        assert(status == (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_matrix_rec_loop_destroy(&loop);
        asig_matrix_rec_loop_destroy(&loop);
        assert(state.live == 0);
        state.remaining = failure;
        asig_matrix_morph morph;
        status = asig_matrix_morph_init(&morph, 8000, 64, &owners[2].matrix, &input, sources, 2, &allocator);
        assert(status == (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_matrix_morph_destroy(&morph);
        asig_matrix_morph_destroy(&morph);
        assert(state.live == 0);
    }

    state.remaining = 100;
    asig_matrix_morph morph;
    assert(asig_matrix_morph_init(&morph, 8000, 64, &owners[2].matrix, &input, sources, 2, &allocator) == ASIG_OK);
    const asig_matrix **old_sources = morph.sources;
    state.remaining = 0;
    assert(asig_matrix_morph_set_sources(&morph, sources, 2) == ASIG_OUT_OF_MEMORY);
    assert(morph.sources == old_sources);
    for (int i = 0; i < 3; i++)
    {
        assert(asig_new_matrix_resize(&owners[i], 4, 2) == ASIG_OK);
    }

    asig_sample before = owners[2].matrix.data[0][0];
    asig_matrix_morph_process(&morph);
    near(owners[2].matrix.data[0][0], before);
    asig_sample *old_scratch = morph.scratch;
    state.remaining = 0;
    assert(asig_matrix_morph_set_matrix(&morph, &owners[2].matrix) == ASIG_OUT_OF_MEMORY);
    assert(morph.scratch == old_scratch && morph.capacity == 2);
    state.remaining = 100;
    assert(asig_matrix_morph_set_matrix(&morph, &owners[2].matrix) == ASIG_OK);
    owners[2].matrix.x_pointer = 0;
    owners[2].matrix.y_pointer = 0;
    samples[0] = INFINITY;
    asig_matrix_morph_process(&morph);
    near(owners[2].matrix.data[0][0], owners[1].matrix.data[0][0] * (asig_sample).999999 +
        owners[0].matrix.data[0][0] * (1 - (asig_sample).999999));
    samples[0] = NAN;
    before = owners[2].matrix.data[0][0];
    asig_matrix_morph_process(&morph);
    near(owners[2].matrix.data[0][0], before);
    asig_matrix_morph_destroy(&morph);
    assert(state.live == 0);
    for (int i = 0; i < 3; i++)
    {
        asig_new_matrix_destroy(&owners[i]);
    }
}

static void test_configuration_and_scheduling(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 18, 2) == ASIG_OK);
    asig_new_matrix matrix;
    assert(asig_new_matrix_init(&matrix, 3, 2, NULL) == ASIG_OK);
    asig_sample samples[64] = {0};
    asig_stream input;
    asig_stream_init(&input, 64, samples, NULL, NULL);
    const asig_matrix *sources[] = {&matrix.matrix, &matrix.matrix};
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_matrix_rec_loop loop;
        asig_matrix_morph morph;
        assert(asig_matrix_rec_loop_init_from_server(&loop, &server, &matrix.matrix, &input, NULL) == ASIG_OK);
        assert(asig_matrix_morph_init_from_server(
            &morph,
            &server,
            &matrix.matrix,
            &input,
            sources,
            2,
            NULL
        ) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(loop.base.sr == (factor == 2 ? 16000 : 4000));
        assert(loop.base.bufsize == (factor == 2 ? 36 : 9));
        assert(morph.base.sr == loop.base.sr && morph.base.bufsize == loop.base.bufsize);
        asig_matrix_rec_loop_destroy(&loop);
        asig_matrix_morph_destroy(&morph);
    }

    asig_matrix_rec_loop loop;
    assert(asig_matrix_rec_loop_init_from_server(&loop, &server, &matrix.matrix, &input, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &loop.base.stream) == ASIG_OK);
    asig_stream_start(&loop.base.stream, 1, 2, 0, 1);
    float output[36];
    asig_server_process(&server, output, NULL, NULL);
    assert(loop.pointer == 0);
    asig_server_process(&server, output, NULL, NULL);
    asig_server_process(&server, output, NULL, NULL);
    assert(!loop.base.stream.active);
    size_t progress = loop.pointer;
    asig_object_play(&loop.base);
    assert(loop.pointer == progress);
    asig_server_process(&server, output, NULL, NULL);
    assert(loop.pointer != progress);
    asig_matrix_rec_loop_destroy(&loop);
    assert(server.stream_count == 0);
    asig_new_matrix_destroy(&matrix);
    asig_server_destroy(&server);
}

int main(void)
{
    const int frames[] = {1, 7, 17, 64};
    const int dimensions[][2] = {{1, 1}, {3, 2}, {4, 3}};
    test_failures_and_live_resize();
    test_configuration_and_scheduling();

    return 0;
}
