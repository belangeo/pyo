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

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Fail the test immediately and report the failed condition. */
#define CHECK(c) \
    do \
    { \
        if (!(c)) \
        { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); \
            exit(1); \
        } \
    } while (0)

/* Track allocator calls, live allocations and injected failures. */
typedef asig_sample sample;

/* Track allocator calls, live allocations and injected failures. */
typedef struct
{
    int calls, live, fail;
} allocations;

static void *allocate(void *context, size_t bytes)
{
    allocations *a = context;
    void *p;
    if (++a->calls == a->fail)
        return NULL;
    p = malloc(bytes);
    if (p)
        ++a->live;
    return p;
}

static void *resize(void *context, void *p, size_t bytes)
{
    allocations *a = context;
    CHECK(p != NULL);
    if (++a->calls == a->fail)
        return NULL;
    return realloc(p, bytes);
}

static void release(void *context, void *p)
{
    allocations *a = context;
    CHECK(p && a->live > 0);
    --a->live;
    free(p);
}

static void test_allocation(void)
{
    allocations log = {0};
    asig_allocator allocator = {&log, allocate, resize, release};
    asig_sine s = {0};
    int i;
    CHECK(asig_object_init(NULL, 48000, 4, NULL, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_sine_init(&s, 48000, 0, &allocator) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_sine_init(&s, 48000, -1, &allocator) == ASIG_INVALID_ARGUMENT);
    for (i = 0; i < 3; ++i)
    {
        asig_allocator bad = allocator;
        if (i == 0)
            bad.alloc = NULL;
        if (i == 1)
            bad.realloc = NULL;
        if (i == 2)
            bad.free = NULL;
        CHECK(asig_sine_init(&s, 48000, 4, &bad) == ASIG_INVALID_ARGUMENT);
        asig_sine_destroy(&s);
    }

    CHECK(log.calls == 0);
    log.fail = 1;
    CHECK(asig_sine_init(&s, 48000, 4, &allocator) == ASIG_OUT_OF_MEMORY);
    CHECK(!s.base.data && log.live == 0);
    asig_sine_destroy(&s);
    log.fail = 0;
    CHECK(asig_sine_init(&s, 48000, 4, &allocator) == ASIG_OK);
    memset(&allocator, 0, sizeof(allocator)); /* Callback copy owns the allocation. */
    CHECK(log.calls == 2 && log.live == 1);
    for (i = 0; i < 4; ++i) CHECK(asig_sine_get_data(&s)[i] == 0);
    asig_sine_process(&s);
    asig_sine_reset(&s);
    CHECK(log.calls == 2);
    asig_sine_destroy(&s);
    CHECK(log.live == 0);
    asig_sine_destroy(&s);
    asig_sine_destroy(NULL);
    asig_object_destroy(NULL);
}

/* Test complete objects, including cached arithmetic and stream callbacks.
 * A zero-Hz quarter-cycle oscillator produces exactly one before arithmetic;
 * a dry Chorus must produce the same result with its own output allocation. */
static void test_arithmetic(void)
{
    asig_sine s;
    asig_chorus c;
    asig_stream mul_stream, add_stream;
    sample mul[4] = {2, -4, 0, -.000001}, add[4] = {.25, -2, 3, 0};
    sample other_mul[4] = {4, 2, -1, 8}, other_add[4] = {1, 3, -2, 4};
    int m, a, i, pass;
    CHECK(asig_sine_init(&s, 48000, 4, NULL) == ASIG_OK);
    CHECK(asig_chorus_init(&c, 48000, 4, asig_sine_get_stream(&s), NULL) == ASIG_OK);
    CHECK(c.base.data != s.base.data && c.base.stream.data == c.base.data);
    asig_stream_init(&mul_stream, 4, mul, NULL, NULL);
    asig_stream_init(&add_stream, 4, add, NULL, NULL);
    asig_sine_set_freq(&s, 0);
    asig_sine_set_phase(&s, .25);
    asig_chorus_set_mix(&c, 0);
    for (m = 0; m < 3; ++m) for (a = 0; a < 3; ++a)
    {
        asig_sine_set_mul(&s, 1);
        asig_sine_set_add(&s, 0);
        asig_sine_process(&s);
        for (pass = 0; pass < 2; ++pass)
        {
            asig_object *o = pass ? &c.base : &s.base;
            if (m == 0)
            {
                if (pass)
                {
                    asig_chorus_set_div(&c, 2);
                    asig_chorus_set_div(&c, 0);
                }
                else
                {
                    asig_sine_set_div(&s, 2);
                    asig_sine_set_div(&s, 0);
                }
            }
            else if (m == 1)
            {
                if (pass)
                    asig_chorus_set_mul_stream(&c, &mul_stream);
                else
                    asig_sine_set_mul_stream(&s, &mul_stream);
            }
            else
            {
                if (pass)
                    asig_chorus_set_div_stream(&c, &mul_stream);
                else
                    asig_sine_set_div_stream(&s, &mul_stream);
            }

            if (a == 0)
            {
                if (pass)
                    asig_chorus_set_sub(&c, .25);
                else
                    asig_sine_set_sub(&s, .25);
            }
            else if (a == 1)
            {
                if (pass)
                    asig_chorus_set_add_stream(&c, &add_stream);
                else
                    asig_sine_set_add_stream(&s, &add_stream);
            }
            else
            {
                if (pass)
                    asig_chorus_set_sub_stream(&c, &add_stream);
                else
                    asig_sine_set_sub_stream(&s, &add_stream);
            }

            for (i = 0; i < 2; ++i)
            {
                int j;
                sample expected[4];
                /* Changing source storage must be observed without a setter. */
                mul_stream.data = i ? other_mul : mul;
                add_stream.data = i ? other_add : add;
                for (j = 0; j < 4; ++j)
                {
                    sample factor = m == 0 ? .5 : mul_stream.data[j];
                    sample offset = a == 0 ? -.25 : add_stream.data[j];
                    if (m == 2 && factor < .00001 && factor > -.00001)
                        factor = .00001;
                    expected[j] = m == 2 ? (sample)1 / factor : factor;
                    expected[j] = a == 2 ? expected[j] - offset : expected[j] + offset;
                }

                o->stream.process(o->stream.object);
                CHECK(memcmp(o->data, expected, sizeof(expected)) == 0);
            }
            /* Restore the unit input before testing Chorus. */
            if (!pass)
            {
                asig_sine_set_mul(&s, 1);
                asig_sine_set_add(&s, 0);
                asig_sine_process(&s);
            }
        }
    }
    /* Disconnecting a stream restores the last scalar values. */
    asig_sine_set_mul_stream(&s, NULL);
    asig_sine_set_add_stream(&s, NULL);
    asig_sine_set_div_stream(&s, NULL);
    asig_sine_set_sub_stream(&s, NULL);
    asig_chorus_set_mul(&c, 2);
    asig_chorus_set_add(&c, 3);
    asig_chorus_set_mul_stream(&c, NULL);
    asig_chorus_set_add_stream(&c, NULL);
    asig_chorus_set_div_stream(&c, NULL);
    asig_chorus_set_sub_stream(&c, NULL);
    asig_chorus_process(&c);
    CHECK(asig_chorus_get_data(&c)[0] == 5);
    asig_chorus_destroy(&c);
    asig_sine_destroy(&s);
}

static void test_graph_lifetime(void)
{
    asig_server server, other;
    asig_sine s, source;
    asig_chorus c;
    asig_stream *stream;
    float out[4];
    int i;
    CHECK(asig_chorus_init(&c, 48000, 4, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    asig_chorus_destroy(&c);
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_init(&other, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    CHECK(asig_sine_init(&s, 48000, 4, NULL) == ASIG_OK);
    CHECK(asig_sine_init(&source, 48000, 4, NULL) == ASIG_OK);
    asig_sine_set_freq(&s, 0);
    asig_sine_set_phase(&s, .25);
    CHECK(asig_chorus_init(&c, 48000, 4, asig_sine_get_stream(&s), NULL) == ASIG_OK);
    asig_chorus_set_mix(&c, 0);
    stream = asig_chorus_get_stream(&c);
    CHECK(!stream->active && stream->data == asig_chorus_get_data(&c));
    CHECK(asig_chorus_set_input(&c, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_chorus_set_input(&c, stream) == ASIG_INVALID_ARGUMENT);
    source.base.stream.bufsize = 1;
    CHECK(asig_chorus_set_input(&c, asig_sine_get_stream(&source)) == ASIG_INVALID_ARGUMENT);
    source.base.stream.bufsize = 4;
    CHECK(asig_chorus_set_input(&c, asig_sine_get_stream(&source)) == ASIG_OK);
    CHECK(asig_chorus_set_input(&c, asig_sine_get_stream(&s)) == ASIG_OK);
    CHECK(asig_server_add(&server, asig_sine_get_stream(&s)) == ASIG_OK);
    CHECK(asig_server_add(&server, stream) == ASIG_OK);
    CHECK(s.base.stream.sid == 1 && stream->sid == 2);
    CHECK(asig_server_add(&other, stream) == ASIG_INVALID_ARGUMENT);
    asig_sine_play(&s);
    asig_chorus_out(&c, 0);
    asig_server_process(&server, out, NULL, NULL);
    for (i = 0; i < 4; ++i) CHECK(out[i] > 0 && c.base.data[i] == 1);
    asig_chorus_play(&c);
    CHECK(stream->active && !stream->todac);
    asig_chorus_stop(&c);
    CHECK(!stream->active && !stream->data[0]);
    asig_sine_out(&s, 0);
    CHECK(s.base.stream.todac);
    asig_sine_stop(&s);
    CHECK(!s.base.stream.active);
    asig_chorus_destroy(&c); /* Automatically unregister the owned stream. */
    CHECK(server.stream_count == 1 && server.streams[0] == asig_sine_get_stream(&s));
    asig_server_clear(&server);
    CHECK(!s.base.stream.server);
    CHECK(asig_server_add(&other, asig_sine_get_stream(&s)) == ASIG_OK);
    asig_server_destroy(&other);
    CHECK(!s.base.stream.server);
    asig_sine_destroy(&s); /* Server-first teardown is safe too. */
    asig_sine_destroy(&source);
    asig_server_destroy(&server);
}

static void test_control_connections(void)
{
    asig_sine s;
    asig_chorus c;
    asig_stream frequency, phase, short_input;
    sample zero[4] = {0}, quarter[4] = {.25, .25, .25, .25};
    CHECK(asig_sine_init(&s, 48000, 4, NULL) == ASIG_OK);
    asig_stream_init(&frequency, 4, zero, NULL, NULL);
    asig_stream_init(&phase, 4, zero, NULL, NULL);
    asig_stream_init(&short_input, 1, zero, NULL, NULL);
    CHECK(asig_chorus_init(&c, 48000, 4, &short_input, NULL) == ASIG_INVALID_ARGUMENT);
    short_input.bufsize = 4;
    short_input.data = NULL;
    CHECK(asig_chorus_init(&c, 48000, 4, &short_input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_sine_set_freq(&s, 0);
    asig_sine_set_phase(&s, .25);
    asig_sine_set_freq_stream(&s, &frequency);
    asig_sine_set_phase_stream(&s, &phase);
    asig_sine_process(&s);
    CHECK(s.base.data[0] == 0);
    phase.data = quarter; /* Observe provider storage changes without reconnecting. */
    asig_sine_process(&s);
    CHECK(s.base.data[0] == 1);
    asig_sine_set_freq_stream(&s, NULL);
    asig_sine_set_phase_stream(&s, NULL);
    asig_sine_process(&s);
    CHECK(s.base.data[0] == 1);
    CHECK(asig_chorus_init(&c, 48000, 4, asig_sine_get_stream(&s), NULL) == ASIG_OK);
    CHECK(asig_chorus_set_input(&c, &short_input) == ASIG_INVALID_ARGUMENT);
    asig_chorus_set_depth_stream(&c, &phase);
    asig_chorus_set_feedback_stream(&c, &phase);
    asig_chorus_set_mix_stream(&c, &phase);
    asig_chorus_set_depth_stream(&c, NULL);
    asig_chorus_set_feedback_stream(&c, NULL);
    asig_chorus_set_mix_stream(&c, NULL);
    CHECK(!c.depth_stream && !c.feedback_stream && !c.mix_stream);
    asig_chorus_process(&c);
    CHECK(c.base.data[0] == .5);
    asig_chorus_destroy(&c);
    asig_sine_destroy(&s);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "object") == 0)
        {
            test_allocation();

            return 0;
        }

        return 1;
    }

    test_allocation();
    test_arithmetic();
    test_graph_lifetime();
    test_control_connections();
    puts("Owning processor allocation, arithmetic, connections and lifetime tests passed.");
    return 0;
}
