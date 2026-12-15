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

#include <string.h>
#include <math.h>
#include <assert.h>
#include <float.h>
#include <limits.h>
#include <stdlib.h>

/* Allocation state for exhaustive failure injection and process-allocation checks. */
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

    void *data = malloc(bytes);
    if (data)
    {
        state->live++;
    }

    return data;
}

static void *resize(void *context, void *data, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    return realloc(data, bytes);
}

static void release(void *context, void *data)
{
    allocation_state *state = context;
    if (data)
    {
        state->live--;
        free(data);
    }
}

static void test_storage(void)
{
    assert(!asig_matrix_size_is_valid(0, 1));
    assert(!asig_matrix_size_is_valid(1, 0));
    assert(!asig_matrix_size_is_valid(SIZE_MAX, 2));
    assert(!asig_matrix_size_is_valid(2, SIZE_MAX));
    assert(!asig_matrix_size_is_valid(INT_MAX, INT_MAX));
    assert(!asig_matrix_is_valid(NULL));
    asig_new_matrix matrix;
    assert(asig_new_matrix_init(&matrix, 4, 3, NULL) == ASIG_OK);
    asig_matrix *descriptor = &matrix.matrix;
    asig_sample values[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    asig_matrix_set(descriptor, values);
    assert(asig_matrix_get(descriptor, 2, 1) == 7);
    assert(asig_matrix_interpolate(descriptor, (asig_sample).625, (asig_sample).25) == (asig_sample)6.5);
    assert(asig_matrix_interpolate(descriptor, NAN, 0) == 0);
    assert(asig_matrix_interpolate(descriptor, 0, INFINITY) == 0);
    assert(asig_matrix_interpolate(descriptor, INFINITY, 0) == 0);
    descriptor->x_pointer = 3;
    descriptor->y_pointer = 2;
    assert(asig_new_matrix_resize(&matrix, 2, 1) == ASIG_OK);
    assert(descriptor == &matrix.matrix && descriptor->width == 2 && descriptor->height == 1);
    assert(descriptor->x_pointer == 1 && descriptor->y_pointer == 0);
    assert(descriptor->data[0][0] == 1 && descriptor->data[0][1] == 2 && descriptor->data[0][2] == 0);
    asig_sample scratch[2];
    asig_matrix_blur(descriptor, scratch);
    assert(descriptor->data[0][1] == 2);
    asig_matrix_put(descriptor, 0, 0, (asig_sample).5);
    assert(descriptor->data[1][2] == (asig_sample).5 && descriptor->data[1][0] == 0);
    asig_sample replacement[3] = {1, 2, 3};
    assert(asig_new_matrix_replace(&matrix, 3, 1, replacement) == ASIG_OK);
    assert(descriptor->width == 3 && descriptor->data[0][2] == 3);
    assert(descriptor->data[0][3] == 0 && descriptor->data[1][3] == 0);
    asig_new_matrix_destroy(&matrix);
    asig_new_matrix_destroy(&matrix);
    assert(!asig_matrix_is_valid(descriptor));
}

static void test_cell_bounds(void)
{
    asig_new_matrix matrix;
    assert(asig_new_matrix_init(&matrix, 4, 3, NULL) == ASIG_OK);
    asig_sample expected[20];
    for (size_t i = 0; i < 20; i++)
    {
        matrix.samples[i] = expected[i] = (asig_sample)(i + 1);
    }

    matrix.matrix.x_pointer = 2;
    matrix.matrix.y_pointer = 1;
    size_t invalid_positions[][2] = {{4, 0}, {0, 3}, {4, 3}, {SIZE_MAX, 0}, {0, SIZE_MAX}};
    for (size_t i = 0; i < sizeof(invalid_positions) / sizeof(invalid_positions[0]); i++)
    {
        assert(asig_matrix_get(&matrix.matrix, invalid_positions[i][0], invalid_positions[i][1]) == 0);
        asig_matrix_put(&matrix.matrix, invalid_positions[i][0], invalid_positions[i][1], 0);
        assert(memcmp(matrix.samples, expected, sizeof(expected)) == 0);
        assert(matrix.matrix.x_pointer == 2 && matrix.matrix.y_pointer == 1);
    }

    asig_matrix_put(&matrix.matrix, 3, 2, (asig_sample).75);
    assert(asig_matrix_get(&matrix.matrix, 3, 2) == (asig_sample).75);
    expected[13] = (asig_sample).75;
    assert(memcmp(matrix.samples, expected, sizeof(expected)) == 0);
    assert(matrix.matrix.x_pointer == 2 && matrix.matrix.y_pointer == 1);
    asig_new_matrix_destroy(&matrix);
}

/* Independent two-dimensional Gaussian convolution with a complete output snapshot. */
static void gaussian_blur_reference(asig_matrix *self, asig_sample *scratch)
{
    /* Integer weights of the normalized 3-by-3 Gaussian kernel. */
    static const unsigned int weights[3][3] = {{1, 2, 1}, {2, 4, 2}, {1, 2, 1}};
    for (size_t y = 1; y + 1 < self->height; y++)
    {
        for (size_t x = 1; x + 1 < self->width; x++)
        {
            long double value = 0;
            for (size_t dy = 0; dy < 3; dy++)
            {
                for (size_t dx = 0; dx < 3; dx++)
                {
                    value += (long double)self->data[y + dy - 1][x + dx - 1] * weights[dy][dx] / 16;
                }
            }

            scratch[y * self->width + x] = (asig_sample)value;
        }
    }

    for (size_t y = 1; y + 1 < self->height; y++)
    {
        for (size_t x = 1; x + 1 < self->width; x++)
        {
            self->data[y][x] = scratch[y * self->width + x];
        }
    }
}

static void test_blur_workspace_and_reference(void)
{
    size_t dimensions[][2] = {
        {1, 1}, {1, 9}, {9, 1}, {2, 9}, {9, 2}, {3, 3}, {3, 17}, {17, 3},
        {4, 4}, {5, 7}, {13, 8}, {65, 64}
    };
    for (size_t shape = 0; shape < sizeof(dimensions) / sizeof(dimensions[0]); shape++)
    {
        size_t width = dimensions[shape][0], height = dimensions[shape][1];
        asig_new_matrix actual, original;
        assert(asig_new_matrix_init(&actual, width, height, NULL) == ASIG_OK);
        assert(asig_new_matrix_init(&original, width, height, NULL) == ASIG_OK);
        actual.matrix.x_pointer = width / 2;
        actual.matrix.y_pointer = height / 2;
        size_t count = asig_matrix_blur_scratch_size(&actual.matrix);
        assert(count == (width < 3 || height < 3 ? 0 : 3 * (width - 2)));
        asig_sample *workspace = malloc((count + 2) * sizeof(*workspace));
        asig_sample *reference_workspace = malloc(width * height * sizeof(*reference_workspace));
        assert(workspace && reference_workspace);
        workspace[0] = 1024;
        workspace[count + 1] = -1024;
        size_t samples = (width + 1) * (height + 1);
        for (int pattern = 0; pattern < 4; pattern++)
        {
            uint32_t random_state = 7;
            for (size_t y = 0; y <= height; y++)
            {
                for (size_t x = 0; x <= width; x++)
                {
                    random_state = random_state * UINT32_C(1664525) + UINT32_C(1013904223);
                    asig_sample value;
                    if (pattern == 0)
                    {
                        value = 1;
                    }
                    else if (pattern == 1)
                    {
                        value = x == width / 2 && y == height / 2 ? 1 : 0;
                    }
                    else if (pattern == 2)
                    {
                        value = (asig_sample)(x + y * width);
                    }
                    else
                    {
                        value = (asig_sample)((int)(random_state % 2001) - 1000) / 257;
                    }

                    actual.matrix.data[y][x] = original.matrix.data[y][x] = value;
                }
            }

            for (int pass = 0; pass < 3; pass++)
            {
                for (size_t i = 0; i < count; i++)
                {
                    workspace[i + 1] = NAN;
                }

                asig_matrix_blur(&actual.matrix, count ? workspace + 1 : NULL);
                if (count)
                {
                    gaussian_blur_reference(&original.matrix, reference_workspace);
                }

                for (size_t i = 0; i < samples; i++)
                {
#ifdef ASIG_USE_DOUBLE
                    double tolerance = 1.0e-12;
#else
                    double tolerance = 2.0e-6;
#endif // ASIG_USE_DOUBLE

                    assert(fabs((double)actual.samples[i] - original.samples[i]) <=
                        tolerance * (1 + fabs((double)original.samples[i])));
                    size_t x = i % (width + 1), y = i / (width + 1);
                    if (x == 0 || x >= width - 1 || y == 0 || y >= height - 1)
                    {
                        assert(memcmp(actual.samples + i, original.samples + i, sizeof(*actual.samples)) == 0);
                    }
                }
                assert(workspace[0] == 1024 && workspace[count + 1] == -1024);
                assert(actual.matrix.x_pointer == width / 2 && actual.matrix.y_pointer == height / 2);
            }
        }

        free(workspace);
        free(reference_workspace);
        asig_new_matrix_destroy(&actual);
        asig_new_matrix_destroy(&original);
    }
}

static void test_gaussian_blur_properties(void)
{
    asig_new_matrix impulse;
    assert(asig_new_matrix_init(&impulse, 3, 3, NULL) == ASIG_OK);
    asig_sample impulse_workspace[3];
    for (size_t y = 0; y < 3; y++)
    {
        for (size_t x = 0; x < 3; x++)
        {
            memset(impulse.samples, 0, 16 * sizeof(*impulse.samples));
            impulse.matrix.data[y][x] = 1;
            asig_matrix_blur(&impulse.matrix, impulse_workspace);
            asig_sample expected = (asig_sample)((x == 1 ? 2 : 1) * (y == 1 ? 2 : 1)) / 16;
            assert(impulse.matrix.data[1][1] == expected);
        }
    }

    asig_new_matrix_destroy(&impulse);
    asig_new_matrix matrix, transposed;
    assert(asig_new_matrix_init(&matrix, 7, 5, NULL) == ASIG_OK);
    assert(asig_new_matrix_init(&transposed, 5, 7, NULL) == ASIG_OK);
    asig_sample workspace[15], transposed_workspace[9];
#ifdef ASIG_USE_DOUBLE
    asig_sample maximum = DBL_MAX;
    asig_sample tiny = nextafter(0.0, 1.0);
    double tolerance = 1.0e-12;
#else
    asig_sample maximum = FLT_MAX;
    asig_sample tiny = nextafterf(0.0f, 1.0f);
    double tolerance = 2.0e-6;
#endif // ASIG_USE_DOUBLE

    asig_sample constants[] = {0, 1, -1, (asig_sample).1, maximum, -maximum, tiny, -tiny};
    for (size_t value = 0; value < sizeof(constants) / sizeof(constants[0]); value++)
    {
        for (size_t i = 0; i < 48; i++)
        {
            matrix.samples[i] = constants[value];
        }

        for (int pass = 0; pass < 32; pass++)
        {
            asig_matrix_blur(&matrix.matrix, workspace);
            for (size_t i = 0; i < 48; i++)
            {
                assert(matrix.samples[i] == constants[value]);
            }
        }
    }

    for (size_t y = 0; y < 5; y++)
    {
        for (size_t x = 0; x < 7; x++)
        {
            asig_sample value = (asig_sample)sin((double)x * .17 + (double)y * .29);
            matrix.matrix.data[y][x] = transposed.matrix.data[x][y] = value;
        }
    }

    for (int pass = 0; pass < 5; pass++)
    {
        asig_matrix_blur(&matrix.matrix, workspace);
        asig_matrix_blur(&transposed.matrix, transposed_workspace);
        for (size_t y = 0; y < 5; y++)
        {
            for (size_t x = 0; x < 7; x++)
            {
                assert(fabs((double)matrix.matrix.data[y][x] - transposed.matrix.data[x][y]) <= tolerance);
            }
        }
    }

    asig_new_matrix_destroy(&matrix);
    asig_new_matrix_destroy(&transposed);
}

static void test_allocation_failures(void)
{
    allocation_state state = {100, 0, 0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_new_matrix matrix;
    for (int fail = 0; fail < 2; fail++)
    {
        state.remaining = fail;
        assert(asig_new_matrix_init(&matrix, 4, 3, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_new_matrix_destroy(&matrix);
        assert(state.live == 0);
    }

    state.remaining = 100;
    assert(asig_new_matrix_init(&matrix, 4, 3, &allocator) == ASIG_OK);
    asig_matrix_put(&matrix.matrix, 1, 1, (asig_sample).75);
    matrix.matrix.x_pointer = 2;
    asig_sample **rows = matrix.matrix.data;
    for (int fail = 0; fail < 2; fail++)
    {
        state.remaining = fail;
        assert(asig_new_matrix_resize(&matrix, 8, 9) == ASIG_OUT_OF_MEMORY);
        assert(matrix.matrix.data == rows && matrix.matrix.x_pointer == 2);
        assert(matrix.matrix.data[1][1] == (asig_sample).75 && state.live == 2);
        asig_sample replacement[2] = {1, 2};
        state.remaining = fail;
        assert(asig_new_matrix_replace(&matrix, 2, 1, replacement) == ASIG_OUT_OF_MEMORY);
        assert(matrix.matrix.data == rows && matrix.matrix.x_pointer == 2);
        assert(matrix.matrix.data[1][1] == (asig_sample).75 && state.live == 2);
    }

    asig_sample input[4] = {1, 1, 1, 1};
    asig_stream stream;
    asig_stream_init(&stream, 4, input, NULL, NULL);
    asig_matrix_rec recorder;
    for (int fail = 0; fail < 3; fail++)
    {
        state.remaining = fail;
        assert(asig_matrix_rec_init(&recorder, 48000, 4, &matrix.matrix, &stream, 0, 0,
            &allocator) == ASIG_OUT_OF_MEMORY);
        asig_matrix_rec_destroy(&recorder);
        assert(state.live == 2);
    }

    state.remaining = 100;
    assert(asig_matrix_rec_init(&recorder, 48000, 4, &matrix.matrix, &stream, 0, 0, &allocator) == ASIG_OK);
    int calls = state.calls;
    asig_matrix_rec_play(&recorder);
    asig_matrix_rec_process(&recorder);
    assert(state.calls == calls);
    asig_matrix_pointer reader;
    state.remaining = 0;
    assert(asig_matrix_pointer_init(&reader, 48000, 4, &matrix.matrix, &stream, &stream,
        &allocator) == ASIG_OUT_OF_MEMORY);
    asig_matrix_pointer_destroy(&reader);
    state.remaining = 100;
    assert(asig_matrix_pointer_init(&reader, 48000, 4, &matrix.matrix, &stream, &stream, &allocator) == ASIG_OK);
    calls = state.calls;
    asig_matrix_pointer_process(&reader);
    assert(state.calls == calls);
    assert(asig_matrix_pointer_set_x(&reader, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_matrix_rec_set_matrix(&recorder, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_new_matrix_resize(&matrix, 1, 1) == ASIG_OK);
    asig_matrix_rec_process(&recorder);
    assert(recorder.pointer == 1);
    asig_matrix_pointer_process(&reader);
    asig_matrix_pointer_destroy(&reader);
    asig_matrix_rec_destroy(&recorder);
    asig_new_matrix_destroy(&matrix);
    assert(state.live == 0);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "new_matrix") == 0)
        {
            test_storage();

            return 0;
        }

        return 1;
    }

    test_storage();
    test_cell_bounds();
    test_blur_workspace_and_reference();
    test_gaussian_blur_properties();

    test_allocation_failures();
    return 0;
}
