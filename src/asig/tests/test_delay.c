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

/* Assertions remain active in release builds. */
#define CHECK(condition) \
    do \
    { \
        if (!(condition)) \
        { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

/* Inject failures and count owned allocations. */
typedef struct
{
    int calls;
    int fail;
    int live;
} allocations;

static void compare(asig_sample actual, asig_sample expected)
{
    CHECK(isnan(expected) ? isnan(actual) : actual == expected);
}

/* Select each native output arithmetic mode and independently transform the raw reference block. */

static void test_invalid_arguments(void)
{
    asig_sample data[17] = {0};
    asig_stream input, short_input;
    asig_stream_init(&input, 17, data, NULL, NULL);
    asig_stream_init(&short_input, 16, data, NULL, NULL);
    asig_delay delay;
    CHECK(asig_delay_init(NULL, 8000, 17, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_delay_init(&delay, 8000, 17, NULL, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay_destroy(&delay);
    CHECK(asig_delay_init(&delay, 8000, 17, &short_input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay_destroy(&delay);
    CHECK(asig_delay_init(&delay, 8000, 0, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay_destroy(&delay);
    CHECK(asig_delay_init(&delay, 0, 17, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay_destroy(&delay);
    CHECK(asig_delay_init(&delay, NAN, 17, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay_destroy(&delay);
    CHECK(asig_delay_init(&delay, INFINITY, 17, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay_destroy(&delay);
    const double bad_delay[] = {0, -1, NAN, INFINITY, 0.1 / 8000};
    for (size_t i = 0; i < sizeof(bad_delay) / sizeof(bad_delay[0]); ++i)
    {
        CHECK(asig_delay_init(&delay, 8000, 17, &input, bad_delay[i], NULL) == ASIG_INVALID_ARGUMENT);
        asig_delay_destroy(&delay);
    }

    CHECK(asig_delay_init(&delay, 8000, 17, &input, 0.04, NULL) == ASIG_OK);
    CHECK(asig_delay_set_input(&delay, &short_input) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_delay_set_input(&delay, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_delay_set_input(NULL, &input) == ASIG_INVALID_ARGUMENT);
    CHECK(delay.input == &input);
    CHECK(asig_delay_set_delay_stream(&delay, &short_input) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_delay_set_delay_stream(&delay, &input) == ASIG_OK);
    CHECK(asig_delay_set_delay_stream(&delay, NULL) == ASIG_OK);
    CHECK(!delay.delay_stream && delay.delay == 0.25);
    asig_delay_destroy(&delay);
    asig_delay_destroy(NULL);
    asig_s_delay s_delay;
    CHECK(asig_s_delay_init(NULL, 8000, 17, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_s_delay_init(&s_delay, 8000, 17, NULL, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_s_delay_destroy(&s_delay);
    CHECK(asig_s_delay_init(&s_delay, 8000, 17, &short_input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_s_delay_destroy(&s_delay);
    CHECK(asig_s_delay_init(&s_delay, 8000, 0, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_s_delay_destroy(&s_delay);
    CHECK(asig_s_delay_init(&s_delay, 0, 17, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_s_delay_destroy(&s_delay);
    CHECK(asig_s_delay_init(&s_delay, NAN, 17, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_s_delay_destroy(&s_delay);
    CHECK(asig_s_delay_init(&s_delay, INFINITY, 17, &input, 0.04, NULL) == ASIG_INVALID_ARGUMENT);
    asig_s_delay_destroy(&s_delay);
    const double bad_s_delay[] = {0, -1, NAN, INFINITY, 0.1 / 8000};
    for (size_t i = 0; i < sizeof(bad_s_delay) / sizeof(bad_s_delay[0]); ++i)
    {
        CHECK(asig_s_delay_init(&s_delay, 8000, 17, &input, bad_s_delay[i], NULL) == ASIG_INVALID_ARGUMENT);
        asig_s_delay_destroy(&s_delay);
    }

    CHECK(asig_s_delay_init(&s_delay, 8000, 17, &input, 0.04, NULL) == ASIG_OK);
    CHECK(asig_s_delay_set_input(&s_delay, &short_input) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_s_delay_set_input(&s_delay, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_s_delay_set_input(NULL, &input) == ASIG_INVALID_ARGUMENT);
    CHECK(s_delay.input == &input);
    CHECK(asig_s_delay_set_delay_stream(&s_delay, &short_input) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_s_delay_set_delay_stream(&s_delay, &input) == ASIG_OK);
    CHECK(asig_s_delay_set_delay_stream(&s_delay, NULL) == ASIG_OK);
    CHECK(!s_delay.delay_stream && s_delay.delay == 0.25);
    asig_s_delay_destroy(&s_delay);
    asig_s_delay_destroy(NULL);
    asig_delay1 delay1;
    CHECK(asig_delay1_init(NULL, 8000, 17, &input, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_delay1_init(&delay1, 8000, 17, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay1_destroy(&delay1);
    CHECK(asig_delay1_init(&delay1, 8000, 17, &short_input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay1_destroy(&delay1);
    CHECK(asig_delay1_init(&delay1, 8000, 0, &input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay1_destroy(&delay1);
    CHECK(asig_delay1_init(&delay1, 0, 17, &input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay1_destroy(&delay1);
    CHECK(asig_delay1_init(&delay1, NAN, 17, &input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay1_destroy(&delay1);
    CHECK(asig_delay1_init(&delay1, INFINITY, 17, &input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay1_destroy(&delay1);
    CHECK(asig_delay1_init(&delay1, 8000, 17, &input, NULL) == ASIG_OK);
    CHECK(asig_delay1_set_input(&delay1, &short_input) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_delay1_set_input(&delay1, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_delay1_set_input(NULL, &input) == ASIG_INVALID_ARGUMENT);
    CHECK(delay1.input == &input);
    asig_delay1_destroy(&delay1);
    asig_delay1_destroy(NULL);
#ifndef ASIG_USE_DOUBLE
    CHECK(asig_delay_init(&delay, 1e-39, 17, &input, 3e38, NULL) == ASIG_INVALID_ARGUMENT);
    asig_delay_destroy(&delay);
#endif // ASIG_USE_DOUBLE
}

static void test_server_snapshots_and_scheduling(void)
{
    asig_sample data[34];
    for (int i = 0; i < 34; ++i)
    {
        data[i] = (asig_sample)(0.1 + i * 0.01);
    }

    asig_stream input;
    asig_stream_init(&input, 34, data, NULL, NULL);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 17, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_delay delayed;
    asig_s_delay simple;
    asig_delay1 one;
    CHECK(asig_delay_init_from_server(&delayed, &server, &input, 0.01, NULL) == ASIG_OK);
    CHECK(asig_s_delay_init_from_server(&simple, &server, &input, 0.01, NULL) == ASIG_OK);
    CHECK(asig_delay1_init_from_server(&one, &server, &input, NULL) == ASIG_OK);
    CHECK(delayed.base.sr == 96000 && delayed.base.bufsize == 34);
    CHECK(simple.base.sr == 96000 && simple.base.bufsize == 34);
    CHECK(one.base.sr == 96000 && one.base.bufsize == 34);
    asig_server_end_resampling(&server);
    CHECK(delayed.base.sr == 96000 && delayed.base.bufsize == 34);
    CHECK(simple.base.sr == 96000 && simple.base.bufsize == 34);
    CHECK(one.base.sr == 96000 && one.base.bufsize == 34);
    asig_delay_destroy(&delayed);
    asig_s_delay_destroy(&simple);
    asig_delay1_destroy(&one);
    CHECK(asig_delay_init_from_server(&delayed, &server, &input, 0.01, NULL) == ASIG_OK);
    CHECK(asig_s_delay_init_from_server(&simple, &server, &input, 0.01, NULL) == ASIG_OK);
    CHECK(asig_delay1_init_from_server(&one, &server, &input, NULL) == ASIG_OK);
    CHECK(asig_server_add(&server, &delayed.base.stream) == ASIG_OK);
    CHECK(asig_server_add(&server, &simple.base.stream) == ASIG_OK);
    CHECK(asig_server_add(&server, &one.base.stream) == ASIG_OK);
    asig_stream_start(&delayed.base.stream, 1, 0, 0, 0);
    asig_stream_start(&simple.base.stream, 1, 0, 0, 0);
    asig_stream_start(&one.base.stream, 1, 0, 0, 0);
    float output[17];
    asig_server_process(&server, output, NULL, NULL);
    CHECK(delayed.in_count == 0 && simple.in_count == 0 && one.x1 == 0);
    asig_server_process(&server, output, NULL, NULL);
    CHECK(delayed.in_count == 17 && simple.in_count == 17 && one.x1 == data[16]);
    compare(one.base.data[0], 0);
    for (int i = 1; i < 17; ++i)
    {
        compare(one.base.data[i], data[i - 1]);
    }

    asig_object_stop(&delayed.base);
    asig_object_stop(&simple.base);
    asig_object_stop(&one.base);
    CHECK(delayed.in_count == 17 && simple.in_count == 17 && one.x1 == data[16]);
    for (int i = 0; i < 17; ++i)
    {
        CHECK(delayed.base.data[i] == 0 && simple.base.data[i] == 0 && one.base.data[i] == 0);
    }

    asig_delay_destroy(&delayed);
    CHECK(server.stream_count == 2);
    asig_server_destroy(&server);
    CHECK(!simple.base.stream.server && !one.base.stream.server);
    asig_s_delay_destroy(&simple);
    asig_delay1_destroy(&one);
}

int main(void)
{

    test_invalid_arguments();
    test_server_snapshots_and_scheduling();
    puts("Delay, SDelay and Delay1: references, arithmetic, boundaries and scheduling passed");

    return 0;
}
