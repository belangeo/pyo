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

#include "math_sin.h"
#include "math_cos.h"
#include "math_tan.h"
#include "math_abs.h"
#include "math_sqrt.h"
#include "math_log.h"
#include "math_log10.h"
#include "math_log2.h"
#include "math_floor.h"
#include "math_ceil.h"
#include "math_round.h"
#include "math_tanh.h"
#include "math_exp.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ASIG_USE_DOUBLE
/* Selected precision's finite extremes and adjacent values. */
#define SAMPLE_MIN DBL_MIN
/* Selected precision's largest finite value. */
#define SAMPLE_MAX DBL_MAX
/* Selected precision's next representable value. */
#define SAMPLE_NEXT nextafter
#else
/* Selected precision's finite extremes and adjacent values. */
#define SAMPLE_MIN FLT_MIN
/* Selected precision's largest finite value. */
#define SAMPLE_MAX FLT_MAX
/* Selected precision's next representable value. */
#define SAMPLE_NEXT nextafterf
#endif // ASIG_USE_DOUBLE

/* All unary processors share this test adapter while retaining concrete public APIs. */
typedef struct
{
    const char *name;
    size_t size;
    asig_status (*init)(void *, double, int, const asig_stream *, const asig_allocator *);
    asig_status (*init_from_server)(void *, const asig_server *, const asig_stream *, const asig_allocator *);
    void (*destroy)(void *);
    asig_status (*set_input)(void *, const asig_stream *);
    void (*process)(void *);
    asig_object *(*base)(void *);
    asig_sample (*expected)(asig_sample);
} unary_api;

/* Track live allocations and inject failures at every owned allocation. */
typedef struct
{
    int calls;
    int live;
    int fail_at;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    if (++state->calls == state->fail_at)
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

static asig_status sin_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_sin_init(object, sample_rate, frames, input, allocator);
}

static asig_status sin_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_sin_init_from_server(object, server, input, allocator);
}

static void sin_destroy(void *object)
{
    asig_math_sin_destroy(object);
}

static asig_status sin_set_input(void *object, const asig_stream *input)
{
    return asig_math_sin_set_input(object, input);
}

static void sin_process(void *object)
{
    asig_math_sin_process(object);
}

static asig_object *sin_base(void *object)
{
    asig_math_sin *self = object;

    return &self->base;
}

static asig_status cos_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_cos_init(object, sample_rate, frames, input, allocator);
}

static asig_status cos_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_cos_init_from_server(object, server, input, allocator);
}

static void cos_destroy(void *object)
{
    asig_math_cos_destroy(object);
}

static asig_status cos_set_input(void *object, const asig_stream *input)
{
    return asig_math_cos_set_input(object, input);
}

static void cos_process(void *object)
{
    asig_math_cos_process(object);
}

static asig_object *cos_base(void *object)
{
    asig_math_cos *self = object;

    return &self->base;
}

static asig_status tan_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_tan_init(object, sample_rate, frames, input, allocator);
}

static asig_status tan_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_tan_init_from_server(object, server, input, allocator);
}

static void tan_destroy(void *object)
{
    asig_math_tan_destroy(object);
}

static asig_status tan_set_input(void *object, const asig_stream *input)
{
    return asig_math_tan_set_input(object, input);
}

static void tan_process(void *object)
{
    asig_math_tan_process(object);
}

static asig_object *tan_base(void *object)
{
    asig_math_tan *self = object;

    return &self->base;
}

static asig_status abs_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_abs_init(object, sample_rate, frames, input, allocator);
}

static asig_status abs_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_abs_init_from_server(object, server, input, allocator);
}

static void abs_destroy(void *object)
{
    asig_math_abs_destroy(object);
}

static asig_status abs_set_input(void *object, const asig_stream *input)
{
    return asig_math_abs_set_input(object, input);
}

static void abs_process(void *object)
{
    asig_math_abs_process(object);
}

static asig_object *abs_base(void *object)
{
    asig_math_abs *self = object;

    return &self->base;
}

static asig_status sqrt_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_sqrt_init(object, sample_rate, frames, input, allocator);
}

static asig_status sqrt_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_sqrt_init_from_server(object, server, input, allocator);
}

static void sqrt_destroy(void *object)
{
    asig_math_sqrt_destroy(object);
}

static asig_status sqrt_set_input(void *object, const asig_stream *input)
{
    return asig_math_sqrt_set_input(object, input);
}

static void sqrt_process(void *object)
{
    asig_math_sqrt_process(object);
}

static asig_object *sqrt_base(void *object)
{
    asig_math_sqrt *self = object;

    return &self->base;
}

static asig_status log_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_log_init(object, sample_rate, frames, input, allocator);
}

static asig_status log_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_log_init_from_server(object, server, input, allocator);
}

static void log_destroy(void *object)
{
    asig_math_log_destroy(object);
}

static asig_status log_set_input(void *object, const asig_stream *input)
{
    return asig_math_log_set_input(object, input);
}

static void log_process(void *object)
{
    asig_math_log_process(object);
}

static asig_object *log_base(void *object)
{
    asig_math_log *self = object;

    return &self->base;
}

static asig_status log10_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_log10_init(object, sample_rate, frames, input, allocator);
}

static asig_status log10_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_log10_init_from_server(object, server, input, allocator);
}

static void log10_destroy(void *object)
{
    asig_math_log10_destroy(object);
}

static asig_status log10_set_input(void *object, const asig_stream *input)
{
    return asig_math_log10_set_input(object, input);
}

static void log10_process(void *object)
{
    asig_math_log10_process(object);
}

static asig_object *log10_base(void *object)
{
    asig_math_log10 *self = object;

    return &self->base;
}

static asig_status log2_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_log2_init(object, sample_rate, frames, input, allocator);
}

static asig_status log2_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_log2_init_from_server(object, server, input, allocator);
}

static void log2_destroy(void *object)
{
    asig_math_log2_destroy(object);
}

static asig_status log2_set_input(void *object, const asig_stream *input)
{
    return asig_math_log2_set_input(object, input);
}

static void log2_process(void *object)
{
    asig_math_log2_process(object);
}

static asig_object *log2_base(void *object)
{
    asig_math_log2 *self = object;

    return &self->base;
}

static asig_status floor_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_floor_init(object, sample_rate, frames, input, allocator);
}

static asig_status floor_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_floor_init_from_server(object, server, input, allocator);
}

static void floor_destroy(void *object)
{
    asig_math_floor_destroy(object);
}

static asig_status floor_set_input(void *object, const asig_stream *input)
{
    return asig_math_floor_set_input(object, input);
}

static void floor_process(void *object)
{
    asig_math_floor_process(object);
}

static asig_object *floor_base(void *object)
{
    asig_math_floor *self = object;

    return &self->base;
}

static asig_status ceil_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_ceil_init(object, sample_rate, frames, input, allocator);
}

static asig_status ceil_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_ceil_init_from_server(object, server, input, allocator);
}

static void ceil_destroy(void *object)
{
    asig_math_ceil_destroy(object);
}

static asig_status ceil_set_input(void *object, const asig_stream *input)
{
    return asig_math_ceil_set_input(object, input);
}

static void ceil_process(void *object)
{
    asig_math_ceil_process(object);
}

static asig_object *ceil_base(void *object)
{
    asig_math_ceil *self = object;

    return &self->base;
}

static asig_status round_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_round_init(object, sample_rate, frames, input, allocator);
}

static asig_status round_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_round_init_from_server(object, server, input, allocator);
}

static void round_destroy(void *object)
{
    asig_math_round_destroy(object);
}

static asig_status round_set_input(void *object, const asig_stream *input)
{
    return asig_math_round_set_input(object, input);
}

static void round_process(void *object)
{
    asig_math_round_process(object);
}

static asig_object *round_base(void *object)
{
    asig_math_round *self = object;

    return &self->base;
}

static asig_status tanh_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_tanh_init(object, sample_rate, frames, input, allocator);
}

static asig_status tanh_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_tanh_init_from_server(object, server, input, allocator);
}

static void tanh_destroy(void *object)
{
    asig_math_tanh_destroy(object);
}

static asig_status tanh_set_input(void *object, const asig_stream *input)
{
    return asig_math_tanh_set_input(object, input);
}

static void tanh_process(void *object)
{
    asig_math_tanh_process(object);
}

static asig_object *tanh_base(void *object)
{
    asig_math_tanh *self = object;

    return &self->base;
}

static asig_status exp_init(
    void *object,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_exp_init(object, sample_rate, frames, input, allocator);
}

static asig_status exp_init_from_server(
    void *object,
    const asig_server *server,
    const asig_stream *input,
    const asig_allocator *allocator
)
{
    return asig_math_exp_init_from_server(object, server, input, allocator);
}

static void exp_destroy(void *object)
{
    asig_math_exp_destroy(object);
}

static asig_status exp_set_input(void *object, const asig_stream *input)
{
    return asig_math_exp_set_input(object, input);
}

static void exp_process(void *object)
{
    asig_math_exp_process(object);
}

static asig_object *exp_base(void *object)
{
    asig_math_exp *self = object;

    return &self->base;
}

/* Select the standard-library operation at the public sample precision. */
#ifdef ASIG_USE_DOUBLE
#define TEST_MATH(name) name
#else
#define TEST_MATH(name) name##f
#endif // ASIG_USE_DOUBLE

/* Local wrappers keep imported CRT function addresses out of static initializers on Windows. */
static asig_sample expected_sin(asig_sample value)
{
    return TEST_MATH(sin)(value);
}

static asig_sample expected_cos(asig_sample value)
{
    return TEST_MATH(cos)(value);
}

static asig_sample expected_tan(asig_sample value)
{
    return TEST_MATH(tan)(value);
}

static asig_sample expected_floor(asig_sample value)
{
    return TEST_MATH(floor)(value);
}

static asig_sample expected_ceil(asig_sample value)
{
    return TEST_MATH(ceil)(value);
}

static asig_sample expected_round(asig_sample value)
{
    return TEST_MATH(round)(value);
}

static asig_sample expected_tanh(asig_sample value)
{
    return TEST_MATH(tanh)(value);
}

static asig_sample expected_exp(asig_sample value)
{
    return TEST_MATH(exp)(value);
}

/* Absolute value preserves a signed zero because zero is not negative. */
static asig_sample expected_abs(asig_sample value)
{
    if (value == 0)
    {
        return TEST_MATH(copysign)(0, value);
    }

    return value < 0 ? -value : value;
}

/* The public sqrt domain maps unsupported finite arguments to zero. */
static asig_sample expected_sqrt(asig_sample value)
{
    return value < 0 ? 0 : TEST_MATH(sqrt)(value);
}

/* The public log domain maps unsupported finite arguments to zero. */
static asig_sample expected_log(asig_sample value)
{
    return value <= 0 ? 0 : TEST_MATH(log)(value);
}

/* The public log10 domain maps unsupported finite arguments to zero. */
static asig_sample expected_log10(asig_sample value)
{
    return value <= 0 ? 0 : TEST_MATH(log10)(value);
}

/* The public log2 domain maps unsupported finite arguments to zero. */
static asig_sample expected_log2(asig_sample value)
{
    return value <= 0 ? 0 : TEST_MATH(log2)(value);
}

/* Apply the documented scalar function to each independent input sample. */
static void expected_samples(const unary_api *api, const asig_sample *input, asig_sample *output, int frames)
{
    for (int i = 0; i < frames; i++)
    {
        output[i] = api->expected(input[i]);
    }
}

/* Concrete adapters and standard mathematical expectations. */
static const unary_api processors[] = {
    {"sin", sizeof(asig_math_sin), sin_init, sin_init_from_server, sin_destroy,
        sin_set_input, sin_process, sin_base, expected_sin},
    {"cos", sizeof(asig_math_cos), cos_init, cos_init_from_server, cos_destroy,
        cos_set_input, cos_process, cos_base, expected_cos},
    {"tan", sizeof(asig_math_tan), tan_init, tan_init_from_server, tan_destroy,
        tan_set_input, tan_process, tan_base, expected_tan},
    {"abs", sizeof(asig_math_abs), abs_init, abs_init_from_server, abs_destroy,
        abs_set_input, abs_process, abs_base, expected_abs},
    {"sqrt", sizeof(asig_math_sqrt), sqrt_init, sqrt_init_from_server, sqrt_destroy,
        sqrt_set_input, sqrt_process, sqrt_base, expected_sqrt},
    {"log", sizeof(asig_math_log), log_init, log_init_from_server, log_destroy,
        log_set_input, log_process, log_base, expected_log},
    {"log10", sizeof(asig_math_log10), log10_init, log10_init_from_server, log10_destroy,
        log10_set_input, log10_process, log10_base, expected_log10},
    {"log2", sizeof(asig_math_log2), log2_init, log2_init_from_server, log2_destroy,
        log2_set_input, log2_process, log2_base, expected_log2},
    {"floor", sizeof(asig_math_floor), floor_init, floor_init_from_server, floor_destroy,
        floor_set_input, floor_process, floor_base, expected_floor},
    {"ceil", sizeof(asig_math_ceil), ceil_init, ceil_init_from_server, ceil_destroy,
        ceil_set_input, ceil_process, ceil_base, expected_ceil},
    {"round", sizeof(asig_math_round), round_init, round_init_from_server, round_destroy,
        round_set_input, round_process, round_base, expected_round},
    {"tanh", sizeof(asig_math_tanh), tanh_init, tanh_init_from_server, tanh_destroy,
        tanh_set_input, tanh_process, tanh_base, expected_tanh},
    {"exp", sizeof(asig_math_exp), exp_init, exp_init_from_server, exp_destroy,
        exp_set_input, exp_process, exp_base, expected_exp},
};

/* Compare finite samples bit for bit, including signed zero; allow any quiet NaN payload. */
static void compare(const unary_api *api, const asig_sample *actual, const asig_sample *expected, int frames)
{
    for (int i = 0; i < frames; ++i)
    {
        if (isnan(expected[i]))
        {
            assert(isnan(actual[i]));
        }
        else if (memcmp(&actual[i], &expected[i], sizeof(actual[i])) != 0)
        {
            fprintf(stderr, "%s sample %d: got %.17g, expected %.17g\n", api->name, i, actual[i], expected[i]);
            abort();
        }
    }
}

static void test_arguments_and_allocator(const unary_api *api)
{
    asig_sample data[8] = {0};
    asig_stream input, short_input;
    asig_stream_init(&input, 8, data, NULL, NULL);
    asig_stream_init(&short_input, 7, data, NULL, NULL);
    void *object = calloc(1, api->size);
    assert(object);
    assert(api->init(NULL, 48000, 8, &input, NULL) == ASIG_INVALID_ARGUMENT);
    assert(api->init(object, 48000, 8, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    api->destroy(object);
    assert(api->init(object, 48000, 8, &short_input, NULL) == ASIG_INVALID_ARGUMENT);
    api->destroy(object);
    assert(api->init(object, 48000, -1, &input, NULL) == ASIG_INVALID_ARGUMENT);
    api->destroy(object);
    assert(api->init(object, 48000, 0, &input, NULL) == ASIG_INVALID_ARGUMENT);
    api->destroy(object);
    const double bad_rates[] = {0, -1, NAN, INFINITY};
    for (size_t i = 0; i < sizeof(bad_rates) / sizeof(bad_rates[0]); ++i)
    {
        assert(api->init(object, bad_rates[i], 8, &input, NULL) == ASIG_INVALID_ARGUMENT);
        api->destroy(object);
    }

    allocation_state state = {0};
    asig_allocator allocator = {&state, allocate, resize, release};
    for (int i = 0; i < 3; ++i)
    {
        asig_allocator bad = allocator;
        if (i == 0)
        {
            bad.alloc = NULL;
        }
        else if (i == 1)
        {
            bad.realloc = NULL;
        }
        else
        {
            bad.free = NULL;
        }

        assert(api->init(object, 48000, 8, &input, &bad) == ASIG_INVALID_ARGUMENT);
        api->destroy(object);
        assert(state.calls == 0 && state.live == 0);
    }

    state.fail_at = 1;
    assert(api->init(object, 48000, 8, &input, &allocator) == ASIG_OUT_OF_MEMORY);
    api->destroy(object);
    api->destroy(object);
    assert(state.calls == 1 && state.live == 0);
    state.fail_at = 0;
    assert(api->init(object, 48000, 8, &input, &allocator) == ASIG_OK);
    asig_object *base = api->base(object);
    assert(base->stream.object == object && base->stream.process);
    assert(base->mul == 1 && base->add == 0 && !base->stream.active && !base->stream.server);
    assert(api->set_input(NULL, &input) == ASIG_INVALID_ARGUMENT);
    assert(api->set_input(object, NULL) == ASIG_INVALID_ARGUMENT);
    assert(api->set_input(object, &short_input) == ASIG_INVALID_ARGUMENT);
    assert(api->set_input(object, &base->stream) == ASIG_INVALID_ARGUMENT);
    int calls = state.calls;
    api->process(object);
    assert(state.calls == calls);
    asig_sample expected[8];
    expected_samples(api, data, expected, 8);
    compare(api, base->data, expected, 8);
    api->destroy(object);
    api->destroy(object);
    api->destroy(NULL);
    assert(state.live == 0);
    free(object);
}

static void test_domains_and_ieee(const unary_api *api)
{
    /* Half-integer ties, signed zero, domain endpoints, overflow and nonfinite values. */
    const asig_sample samples[] = {
        -INFINITY, -1000, -88.8, -4.5, -2, -1.5, -1, -0.5, -SAMPLE_MIN, -0.0,
        0.0, SAMPLE_MIN, 0.00001, 0.25, 0.5, 1, 1.5, 2, 2.5, 3.14159265358979323846,
        4.5, 88.8, 1000, INFINITY, NAN, SAMPLE_MAX, -SAMPLE_MAX,
        SAMPLE_NEXT(0, 1), -SAMPLE_NEXT(0, 1), SAMPLE_NEXT(0.5, 0), SAMPLE_NEXT(0.5, 1),
        SAMPLE_NEXT(-0.5, -1), SAMPLE_NEXT(-0.5, 0)
    };
    enum
    {
        FRAMES = sizeof(samples) / sizeof(samples[0])
    };
    asig_sample input_data[FRAMES], expected[FRAMES];
    asig_stream input;
    asig_stream_init(&input, FRAMES, input_data, NULL, NULL);
    const double rates[] = {1, 44100, 192000};
    const int sizes[] = {1, 7, FRAMES};
    void *object = calloc(1, api->size);
    assert(object);
    for (int rate = 0; rate < 3; ++rate)
    {
        for (int size = 0; size < 3; ++size)
        {
            int frames = sizes[size];
            assert(api->init(object, rates[rate], frames, &input, NULL) == ASIG_OK);
            for (int block = 0; block < FRAMES; ++block)
            {
                for (int i = 0; i < frames; ++i)
                {
                    input_data[i] = samples[(i + block) % FRAMES];
                }

                expected_samples(api, input_data, expected, frames);
                api->process(object);
                compare(api, api->base(object)->data, expected, frames);
            }

            api->destroy(object);
        }
    }

    free(object);
}

static void expected_arithmetic(
    asig_sample *data,
    int frames,
    int mul_mode,
    int add_mode,
    const asig_sample *mul,
    const asig_sample *add
)
{
    for (int i = 0; i < frames; ++i)
    {
        asig_sample m = mul_mode ? mul[i] : (asig_sample)1.234567891;
        asig_sample a = add_mode ? add[i] : (asig_sample)-0.345678912;
        asig_sample old = data[i];
        if (mul_mode == 2)
        {
            if (m < 0.00001 && m > -0.00001)
            {
                m = 0.00001;
            }

            data[i] = add_mode == 2 ? old / m - a : old / m + a;
        }
        else
        {
            data[i] = add_mode == 2 ? m * old - a : m * old + a;
        }
    }
}

static void test_arithmetic_and_input_replacement(const unary_api *api)
{
    enum
    {
        FRAMES = 17
    };
    asig_sample input_data[FRAMES], other_data[FRAMES], mul_data[FRAMES], add_data[FRAMES], expected[FRAMES];
    for (int i = 0; i < FRAMES; ++i)
    {
        input_data[i] = (asig_sample)(0.01 + 0.15 * i);
        other_data[i] = (asig_sample)(0.2 + 0.05 * i);
        mul_data[i] = (asig_sample)(i % 3 ? -0.2 + i * 0.02 : -0.000001);
        add_data[i] = (asig_sample)(0.3 - i * 0.01);
    }

    asig_stream input, other, mul, add;
    asig_stream_init(&input, FRAMES, input_data, NULL, NULL);
    asig_stream_init(&other, FRAMES, other_data, NULL, NULL);
    asig_stream_init(&mul, FRAMES, mul_data, NULL, NULL);
    asig_stream_init(&add, FRAMES, add_data, NULL, NULL);
    void *object = calloc(1, api->size);
    assert(object);
    assert(api->init(object, 48000, FRAMES, &input, NULL) == ASIG_OK);
    asig_object *base = api->base(object);
    for (int repeat = 0; repeat < 2; ++repeat)
    {
        if (repeat)
        {
            assert(api->set_input(object, &other) == ASIG_OK);
        }

        for (int mul_mode = 0; mul_mode < 3; ++mul_mode)
        {
            for (int add_mode = 0; add_mode < 3; ++add_mode)
            {
                asig_object_set_mul(base, 1.234567891);
                asig_object_set_add(base, -0.345678912);
                if (mul_mode == 1)
                {
                    asig_object_set_mul_stream(base, &mul);
                }
                else if (mul_mode == 2)
                {
                    asig_object_set_div_stream(base, &mul);
                }

                if (add_mode == 1)
                {
                    asig_object_set_add_stream(base, &add);
                }
                else if (add_mode == 2)
                {
                    asig_object_set_sub_stream(base, &add);
                }

                expected_samples(api, repeat ? other_data : input_data, expected, FRAMES);
                expected_arithmetic(expected, FRAMES, mul_mode, add_mode, mul_data, add_data);
                api->process(object);
                compare(api, base->data, expected, FRAMES);
            }
        }
    }

    asig_object_set_sub(base, 0.25);
    asig_object_set_div(base, 2);
    assert(base->mul == 0.5 && base->add == -0.25 && !base->mul_stream && !base->add_stream);
    asig_object_set_div(base, 0);
    assert(base->mul == 0.5);
    api->destroy(object);
    free(object);
}

static void test_server_and_scheduling(const unary_api *api)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    asig_sample input_data[16];
    for (int i = 0; i < 16; ++i)
    {
        input_data[i] = (asig_sample)(0.2 + 0.01 * i);
    }

    asig_stream input;
    asig_stream_init(&input, 16, input_data, NULL, NULL);
    void *object = calloc(1, api->size);
    assert(object);
    assert(api->init_from_server(object, NULL, &input, NULL) == ASIG_INVALID_ARGUMENT);
    api->destroy(object);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    assert(api->init_from_server(object, &server, &input, NULL) == ASIG_OK);
    asig_object *base = api->base(object);
    assert(base->sr == 96000 && base->bufsize == 16);
    asig_server_end_resampling(&server);
    assert(base->sr == 96000 && base->bufsize == 16);
    assert(asig_server_add(&server, &base->stream) == ASIG_OK);
    api->destroy(object);
    assert(server.stream_count == 0);
    assert(api->init_from_server(object, &server, &input, NULL) == ASIG_OK);
    base = api->base(object);
    assert(base->sr == 48000 && base->bufsize == 8);
    assert(asig_server_add(&server, &base->stream) == ASIG_OK);
    float output[8];
    asig_sample expected[8];
    expected_samples(api, input_data, expected, 8);
    asig_stream_start(&base->stream, 1, 0, 0, 1);
    asig_server_process(&server, output, NULL, NULL);
    for (int i = 0; i < 8; ++i)
    {
        assert(base->data[i] == 0);
    }

    asig_server_process(&server, output, NULL, NULL);
    compare(api, base->data, expected, 8);
    assert(base->stream.active);
    asig_object_stop(base);
    assert(!base->stream.active);
    for (int i = 0; i < 8; ++i)
    {
        assert(base->data[i] == 0);
    }

    asig_object_play(base);
    assert(base->stream.active && !base->stream.todac);
    asig_server_destroy(&server);
    assert(!base->stream.server);
    api->destroy(object);
    free(object);
}

int main(void)
{
    for (size_t i = 0; i < sizeof(processors) / sizeof(processors[0]); ++i)
    {
        const unary_api *api = &processors[i];
        test_arguments_and_allocator(api);
        test_domains_and_ieee(api);
        test_arithmetic_and_input_replacement(api);
        test_server_and_scheduling(api);
    }

    puts("13 unary math processors: reference, arithmetic, allocation, streams and scheduling passed");

    return 0;
}
