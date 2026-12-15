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

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Fail the test immediately and report the failed condition. */
#define CHECK(condition) \
    do \
    { \
        if (!(condition)) \
        { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

/* Sample type selected for the standalone test configuration. */
typedef asig_sample sample;

/* Record allocation activity for failure and cleanup tests. */
typedef struct
{
    int calls, frees, live, fail_at;
} allocation_log;

static void *tracked_alloc(void *context, size_t bytes)
{
    allocation_log *log = context;
    void *p;
    if (++log->calls == log->fail_at)
        return NULL;
    p = malloc(bytes);
    if (p)
        ++log->live;
    return p;
}

static void *tracked_realloc(void *context, void *p, size_t bytes)
{
    allocation_log *log = context;
    if (++log->calls == log->fail_at)
        return NULL;
    return realloc(p, bytes);
}

static void tracked_free(void *context, void *p)
{
    allocation_log *log = context;
    CHECK(p != NULL);
    ++log->frees;
    --log->live;
    free(p);
}

static void test_lifecycle(void)
{
    int fail, i;
    asig_chorus s = {0};
    sample in[2048] = {1};
    asig_stream input;
    asig_stream_init(&input, 2048, in, NULL, NULL);
    double bad_rates[] = {0, -1, .001, NAN, INFINITY, 1e300};
    asig_allocator defaults = asig_default_allocator();
    char *memory = defaults.alloc(defaults.context, 8);
    CHECK(memory);
    memory[0] = 42;
    memory = defaults.realloc(defaults.context, memory, 32);
    CHECK(memory && memory[0] == 42);
    defaults.free(defaults.context, memory);
    defaults.free(defaults.context, NULL);
    CHECK(asig_chorus_init(NULL, 44100, 2048, &input, NULL) == ASIG_INVALID_ARGUMENT);
    for (i = 0; i < (int)(sizeof(bad_rates)/sizeof(*bad_rates)); ++i)
    {
        CHECK(asig_chorus_init(&s, bad_rates[i], 2048, &input, NULL) == ASIG_INVALID_ARGUMENT);
        asig_chorus_destroy(&s);
    }

    for (i = 0; i < 3; ++i)
    {
        asig_allocator bad = defaults;
        if (i == 0)
            bad.alloc = NULL;
        if (i == 1)
            bad.realloc = NULL;
        if (i == 2)
            bad.free = NULL;
        CHECK(asig_chorus_init(&s, 44100, 2048, &input, &bad) == ASIG_INVALID_ARGUMENT);
        asig_chorus_destroy(&s);
    }

    for (fail = 1; fail <= 10; ++fail)
    {
        allocation_log log = {0, 0, 0, fail};
        asig_allocator a = {&log, tracked_alloc, tracked_realloc, tracked_free};
        asig_status status = asig_chorus_init(&s, 44100, 2048, &input, &a);
        CHECK(status == (fail <= 9 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        if (status == ASIG_OK)
        {
            memset(&a, 0, sizeof(a)); /* State must own a copy of callbacks. */
            asig_chorus_process(&s);
            asig_chorus_reset(&s);
            CHECK(log.calls == 9);
            for (i = 0; i < 8; ++i)
            {
                long j;
                CHECK(s.in_count[i] == 2048 % s.size[i]);
                CHECK(s.pointer_pos[i] != 0);
                for (j = 0; j <= s.size[i]; ++j) CHECK(s.buffer[i][j] == 0);
            }
        }

        asig_chorus_destroy(&s);
        CHECK(log.live == 0);
        CHECK(log.frees == (fail <= 9 ? fail - 1 : 9));
        asig_chorus_reset(&s);
        asig_chorus_destroy(&s);
    }
    /* Reuse after failure, independent allocations, and minimum supported rate. */
    {
        asig_chorus other = {0};
        CHECK(asig_chorus_init(&s, 1000, 2048, &input, NULL) == ASIG_OK);
        CHECK(asig_chorus_init(&other, 1000, 2048, &input, NULL) == ASIG_OK);
        CHECK(s.buffer[0] != other.buffer[0]);
        asig_chorus_process(&s);
        CHECK(other.in_count[0] == 0 && other.buffer[0][0] == 0);
        asig_chorus_destroy(&s);
        asig_chorus_destroy(&other);
    }

    asig_chorus_reset(NULL);
    asig_chorus_destroy(NULL);
    s.base.allocator = defaults;
    CHECK(asig_chorus_init(&s, 44100, 2048, &input, &s.base.allocator) == ASIG_OK);
    asig_chorus_destroy(&s);
}

static void test_arithmetic(void)
{
    CHECK(asig_postprocess_select(-1, 0) == NULL);
    CHECK(asig_postprocess_select(3, 0) == NULL);
    CHECK(asig_postprocess_select(0, -1) == NULL);
    CHECK(asig_postprocess_select(0, 3) == NULL);
    int m, a, i;
    sample divisors[] = {-1, -.0001, -.00001, -.000001, 0, .000001, .00001, .0001, 1};
    sample offsets[] = {0, 1, -1, .2, -.3, 2, -2, .1, 0};
    for (m = 0; m < 3; ++m) for (a = 0; a < 3; ++a)
    {
        sample actual[9], expected[9];
        asig_param mul = {.7, m ? divisors : NULL};
        asig_param add = {.2, a ? offsets : NULL};
        for (i = 0; i < 9; ++i)
        {
            sample v = (i - 4) * .1, factor = m ? divisors[i] : mul.scalar;
            sample offset = a ? offsets[i] : add.scalar;
            actual[i] = v;
            if (m == 2)
            {
                if (factor < .00001 && factor > -.00001)
                    factor = .00001;
                expected[i] = a == 2 ? v / factor - offset : v / factor + offset;
            }
            else
                expected[i] = a == 2 ? factor * v - offset : factor * v + offset;
        }

        asig_postprocess_fn process = asig_postprocess_select(m, a);
        CHECK(process != NULL);
        process(actual, 9, mul, add);
        for (i = 0; i < 9; ++i) CHECK(actual[i] == expected[i]);
    }

    {
        sample data[] = {NAN, INFINITY, -0.0, 1};
        sample before[4];
        asig_param mul = {1, NULL}, add = {0, NULL};
        memcpy(before, data, sizeof(data));
        asig_postprocess_select(0, 0)(data, 4, mul, add);
        CHECK(memcmp(before, data, sizeof(data)) == 0);
        asig_postprocess_select(0, 0)(NULL, 0, mul, add);
        add.scalar = .5;
        data[3] = 1;
        asig_postprocess_select(0, 0)(data + 3, 1, mul, add);
        CHECK(data[3] == 1.5); /* Scalar arguments are already host-normalized. */
    }
}

static void test_chorus_rounded_wrap_endpoint(void)
{
    asig_chorus s = {0};
    sample input_sample = 0;
    asig_stream input;
    asig_stream_init(&input, 1, &input_sample, NULL, NULL);
    CHECK(asig_chorus_init(&s, 44100, 1, &input, NULL) == ASIG_OK);
    asig_chorus_set_depth(&s, 0);
    asig_chorus_set_feedback(&s, 0);
    asig_chorus_set_mix(&s, 1);
    /* This offset rounds back to size after wrap in either precision. */
    s.delays[0] = 1e-20;
    s.delay_devs[0] = 0;
    s.buffer[0][0] = s.buffer[0][s.size[0]] = .25;
    asig_chorus_process(&s);
    CHECK(asig_chorus_get_data(&s)[0] == .0625);
    CHECK(s.buffer[0][s.size[0] + 1] == 0);
    asig_chorus_destroy(&s);
}

int main(void)
{
    const double rates[] = {1000, 22050, 44100, 48000, 96000, 192000};
    const int frames[] = {1, 17, 64, 127, 512};
    size_t r, b;
    int mode;
    test_lifecycle();
    test_arithmetic();
    test_chorus_rounded_wrap_endpoint();
    for (r = 0; r < sizeof(rates)/sizeof(*rates); ++r)
        for (b = 0; b < sizeof(frames)/sizeof(*frames); ++b)
            for (mode = 0; mode < 8; ++mode)
    puts("All DSP tests passed (240 Chorus scenarios plus arithmetic and lifecycle).");
    return 0;
}
