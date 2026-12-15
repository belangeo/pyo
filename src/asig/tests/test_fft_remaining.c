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

#include "asig.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Allocator failure injection and outstanding-allocation accounting. */
typedef struct
{
    int remaining;
    int live;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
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

static void test_failures(void)
{
    asig_sample input[8] = {0}, impulse[19] = {1, 0.5};
    asig_stream source;
    asig_stream_init(&source, 8, input, NULL, NULL);
    const asig_stream *inputs[2] = {&source, &source};
    asig_new_matrix matrix;
    assert(asig_new_matrix_init(&matrix, 4, 4, NULL) == ASIG_OK);
    for (int fail = 0; fail < 10; fail++)
    {
        allocation_state state = {fail, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_frame_delta delta;
        asig_frame_accum accum;
        asig_vectral vectral;
        asig_spectrum spectrum;
        asig_ifft_matrix inverse;
        asig_cvl_verb reverb;
        asig_status status = asig_frame_delta_init(&delta, 48000, 8, inputs, 32, 2, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_frame_delta_destroy(&delta);
        assert(state.live == 0);
        state.remaining = fail;
        status = asig_frame_accum_init(&accum, 48000, 8, inputs, 32, 2, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_frame_accum_destroy(&accum);
        assert(state.live == 0);
        state.remaining = fail;
        status = asig_vectral_init(&vectral, 48000, 8, inputs, 32, 2, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_vectral_destroy(&vectral);
        assert(state.live == 0);
        state.remaining = fail;
        status = asig_spectrum_init(&spectrum, 48000, 8, &source, 32, ASIG_WINDOW_HANN, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_spectrum_destroy(&spectrum);
        assert(state.live == 0);
        state.remaining = fail;
        status = asig_ifft_matrix_init(
            &inverse,
            48000,
            8,
            &matrix.matrix,
            &source,
            &source,
            32,
            0,
            ASIG_WINDOW_HANN,
            &allocator
        );
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_ifft_matrix_destroy(&inverse);
        assert(state.live == 0);
        state.remaining = fail;
        status = asig_cvl_verb_init(&reverb, 48000, 8, &source, impulse, 19, 8, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_cvl_verb_destroy(&reverb);
        assert(state.live == 0);
    }

    asig_cvl_verb reverb;
    assert(asig_cvl_verb_init(&reverb, 48000, 8, &source, impulse, 0, 8, NULL) == ASIG_INVALID_ARGUMENT);
    asig_cvl_verb_destroy(&reverb);
    asig_new_matrix_destroy(&matrix);
}

static void test_transactional_resize(void)
{
    asig_sample input[8] = {0};
    asig_stream source;
    asig_stream_init(&source, 8, input, NULL, NULL);
    const asig_stream *inputs[2] = {&source, &source};
    allocation_state state = {100, 0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_frame_delta delta;
    asig_frame_accum accum;
    asig_vectral vectral;
    asig_spectrum spectrum;
    asig_ifft_matrix inverse;
    asig_new_matrix matrix;
    assert(asig_new_matrix_init(&matrix, 4, 4, NULL) == ASIG_OK);
    assert(asig_frame_delta_init(&delta, 48000, 8, inputs, 32, 2, &allocator) == ASIG_OK);
    assert(asig_frame_accum_init(&accum, 48000, 8, inputs, 32, 2, &allocator) == ASIG_OK);
    assert(asig_vectral_init(&vectral, 48000, 8, inputs, 32, 2, &allocator) == ASIG_OK);
    assert(asig_spectrum_init(&spectrum, 48000, 8, &source, 32, ASIG_WINDOW_HANN, &allocator) == ASIG_OK);
    assert(asig_ifft_matrix_init(
        &inverse,
        48000,
        8,
        &matrix.matrix,
        &source,
        &source,
        32,
        0,
        ASIG_WINDOW_HANN,
        &allocator
    ) == ASIG_OK);
    asig_sample *history = delta.history, *storage = spectrum.storage;
    state.remaining = 0;
    assert(asig_frame_delta_set_frame_size(&delta, 64) == ASIG_OUT_OF_MEMORY);
    assert(delta.history == history && delta.frame_size == 32);
    state.remaining = 0;
    assert(asig_frame_accum_set_frame_size(&accum, 64) == ASIG_OUT_OF_MEMORY);
    assert(accum.frame_size == 32);
    state.remaining = 0;
    assert(asig_vectral_set_frame_size(&vectral, 64) == ASIG_OUT_OF_MEMORY);
    assert(vectral.frame_size == 32);
    state.remaining = 0;
    assert(asig_spectrum_set_size(&spectrum, 64) == ASIG_OUT_OF_MEMORY);
    assert(spectrum.storage == storage && spectrum.size == 32);
    state.remaining = 0;
    assert(asig_ifft_matrix_set_size(&inverse, 64, 0) == ASIG_OUT_OF_MEMORY);
    assert(inverse.size == 32);
    asig_frame_delta_process(&delta);
    asig_frame_accum_process(&accum);
    asig_vectral_process(&vectral);
    asig_spectrum_process(&spectrum);
    asig_ifft_matrix_process(&inverse);
    asig_frame_delta_destroy(&delta);
    asig_frame_accum_destroy(&accum);
    asig_vectral_destroy(&vectral);
    asig_spectrum_destroy(&spectrum);
    asig_ifft_matrix_destroy(&inverse);
    asig_new_matrix_destroy(&matrix);
    assert(state.live == 0);
}

static void test_scheduling_and_snapshot(void)
{
    asig_sample input[14];
    for (int i = 0; i < 14; i++)
    {
        input[i] = 0.2;
    }

    asig_stream source;
    asig_stream_init(&source, 14, input, NULL, NULL);
    const asig_stream *inputs[1] = {&source};
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 7, 1) == ASIG_OK);
    asig_frame_delta delta;
    asig_frame_accum accum;
    asig_vectral vectral;
    asig_spectrum spectrum;
    asig_cvl_verb reverb;
    asig_new_matrix matrix;
    asig_ifft_matrix inverse;
    assert(asig_new_matrix_init(&matrix, 4, 4, NULL) == ASIG_OK);
    assert(asig_frame_delta_init(&delta, 48000, 7, inputs, 32, 1, NULL) == ASIG_OK);
    assert(asig_frame_accum_init(&accum, 48000, 7, inputs, 32, 1, NULL) == ASIG_OK);
    assert(asig_vectral_init(&vectral, 48000, 7, inputs, 32, 1, NULL) == ASIG_OK);
    assert(asig_spectrum_init(&spectrum, 48000, 7, &source, 32, ASIG_WINDOW_RECTANGULAR, NULL) == ASIG_OK);
    assert(asig_cvl_verb_init(&reverb, 48000, 7, &source, input, 14, 16, NULL) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    assert(asig_ifft_matrix_init_from_server(
        &inverse,
        &server,
        &matrix.matrix,
        &source,
        &source,
        32,
        0,
        ASIG_WINDOW_RECTANGULAR,
        NULL
    ) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(inverse.base.sr == 96000 && inverse.base.bufsize == 14);
    asig_ifft_matrix_destroy(&inverse);
    assert(asig_ifft_matrix_init_from_server(
        &inverse,
        &server,
        &matrix.matrix,
        &source,
        &source,
        32,
        0,
        ASIG_WINDOW_RECTANGULAR,
        NULL
    ) == ASIG_OK);
    asig_stream *streams[] = {
        &delta.base.stream, &accum.base.stream, &vectral.base.stream,
        &spectrum.base.stream, &reverb.base.stream, &inverse.base.stream
    };
    for (int i = 0; i < 6; i++)
    {
        assert(asig_server_add(&server, streams[i]) == ASIG_OK);
        asig_stream_start(streams[i], 1, 2, 0, 0);
    }

    asig_output view;
    assert(asig_output_init(&view, 48000, 7, &delta.base.outputs[0], NULL) == ASIG_OK);
    assert(asig_server_add(&server, &view.base.stream) == ASIG_OK);
    asig_object_set_mul(&view.base, 2);
    asig_object_play(&view.base);
    float output[7];
    asig_server_process(&server, output, NULL, NULL);
    assert(delta.count == 0 && accum.count == 0 && vectral.count == 0);
    asig_server_process(&server, output, NULL, NULL);
    assert(delta.count == 7 && accum.count == 7 && vectral.count == 7);
    near(view.base.data[0], 0.4);
    for (int i = 0; i < 6; i++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(delta.count == 14 && accum.count == 14 && vectral.count == 14);
    for (int i = 0; i < 6; i++)
    {
        assert(!streams[i]->active);
    }

    /* A stopped producer retains its raw block for separately active output views. */
    near(view.base.data[0], delta.base.outputs[0].data[0] * 2);
    asig_output_destroy(&view);
    asig_frame_delta_destroy(&delta);
    asig_frame_accum_destroy(&accum);
    asig_vectral_destroy(&vectral);
    asig_spectrum_destroy(&spectrum);
    asig_cvl_verb_destroy(&reverb);
    asig_ifft_matrix_destroy(&inverse);
    asig_new_matrix_destroy(&matrix);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_output_arithmetic_modes(void)
{
    asig_sample input[8], control[8], impulse[2] = {1, 0};
    for (int i = 0; i < 8; i++)
    {
        input[i] = 0.25;
        control[i] = 0.5;
    }

    asig_stream source, modulation;
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_stream_init(&modulation, 8, control, NULL, NULL);
    asig_cvl_verb reverb;
    assert(asig_cvl_verb_init(&reverb, 48000, 8, &source, impulse, 2, 8, NULL) == ASIG_OK);
    assert(asig_cvl_verb_set_bal(&reverb, 0, NULL) == ASIG_OK);
    for (int mul_mode = 0; mul_mode < 3; mul_mode++)
    {
        for (int add_mode = 0; add_mode < 3; add_mode++)
        {
            if (mul_mode == 0)
            {
                asig_object_set_mul(&reverb.base, 2);
            }
            else if (mul_mode == 1)
            {
                asig_object_set_mul_stream(&reverb.base, &modulation);
            }
            else
            {
                asig_object_set_div_stream(&reverb.base, &modulation);
            }

            if (add_mode == 0)
            {
                asig_object_set_add(&reverb.base, 0.1);
            }
            else if (add_mode == 1)
            {
                asig_object_set_add_stream(&reverb.base, &modulation);
            }
            else
            {
                asig_object_set_sub_stream(&reverb.base, &modulation);
            }

            asig_sample expected = mul_mode == 1 ? 0.125 : 0.5;
            expected += add_mode == 0 ? (asig_sample)0.1 : add_mode == 1 ? 0.5 : -0.5;
            asig_cvl_verb_process(&reverb);
            for (int i = 0; i < 8; i++)
            {
                near(reverb.base.data[i], expected);
            }
        }
    }

    asig_cvl_verb_destroy(&reverb);
}

static void test_invalid_native_dimensions(void)
{
    asig_sample input[8] = {0}, impulse[1] = {1};
    asig_stream source;
    asig_stream_init(&source, 8, input, NULL, NULL);
    const asig_stream *inputs[2] = {&source, &source};
    asig_new_matrix matrix;
    assert(asig_new_matrix_init(&matrix, 4, 4, NULL) == ASIG_OK);
    int invalid_sizes[] = {0, 1, -1, 3, INT_MAX};
    for (size_t i = 0; i < sizeof(invalid_sizes) / sizeof(invalid_sizes[0]); i++)
    {
        int size = invalid_sizes[i];
        asig_frame_delta delta;
        asig_frame_accum accum;
        asig_vectral vectral;
        asig_spectrum spectrum;
        asig_ifft_matrix inverse;
        asig_cvl_verb reverb;
        assert(asig_frame_delta_init(&delta, 48000, 8, inputs, size, 2, NULL) == ASIG_INVALID_ARGUMENT);
        assert(asig_frame_accum_init(&accum, 48000, 8, inputs, size, 2, NULL) == ASIG_INVALID_ARGUMENT);
        assert(asig_vectral_init(&vectral, 48000, 8, inputs, size, 2, NULL) == ASIG_INVALID_ARGUMENT);
        assert(asig_spectrum_init(&spectrum, 48000, 8, &source, size, ASIG_WINDOW_HANN, NULL) == ASIG_INVALID_ARGUMENT);
        assert(asig_ifft_matrix_init(
            &inverse,
            48000,
            8,
            &matrix.matrix,
            &source,
            &source,
            size,
            0,
            ASIG_WINDOW_HANN,
            NULL
        ) == ASIG_INVALID_ARGUMENT);
        assert(asig_cvl_verb_init(&reverb, 48000, 8, &source, impulse, 1, size, NULL) == ASIG_INVALID_ARGUMENT);
        asig_frame_delta_destroy(&delta);
        asig_frame_accum_destroy(&accum);
        asig_vectral_destroy(&vectral);
        asig_spectrum_destroy(&spectrum);
        asig_ifft_matrix_destroy(&inverse);
        asig_cvl_verb_destroy(&reverb);
    }

    asig_frame_delta delta;
    assert(asig_frame_delta_init(&delta, 48000, 8, inputs, 32, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_frame_delta_destroy(&delta);
    assert(asig_frame_delta_init(&delta, 48000, 8, inputs, 32, -1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_frame_delta_destroy(&delta);
    assert(asig_frame_delta_init(&delta, 48000, 8, inputs, 32, 33, NULL) == ASIG_INVALID_ARGUMENT);
    asig_frame_delta_destroy(&delta);
    asig_new_matrix_destroy(&matrix);
}

int main(void)
{

    test_transactional_resize();
    test_scheduling_and_snapshot();
    test_output_arithmetic_modes();
    test_failures();
    test_invalid_native_dimensions();

    return 0;
}
