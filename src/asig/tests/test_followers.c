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

#include "follower.h"
#include "follower2.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Output block size used by the independent numerical comparisons. */
enum
{
    FRAMES = 19
};

/* Allocation failure injection never succeeds. */
static void *fail_allocate(void *context, size_t bytes)
{
    (void)context;
    (void)bytes;

    return NULL;
}

static void *fail_resize(void *context, void *pointer, size_t bytes)
{
    (void)context;
    (void)pointer;
    (void)bytes;

    return NULL;
}

static void fail_release(void *context, void *pointer)
{
    (void)context;
    assert(pointer == NULL);
}

static void test_limits(void)
{
    asig_sample data[FRAMES] = {0};
    asig_stream input;
    asig_stream_init(&input, FRAMES, data, NULL, NULL);
    asig_follower first = {0};
    asig_follower2 second = {0};
    asig_allocator allocator = {NULL, fail_allocate, fail_resize, fail_release};
    assert(asig_follower_init(NULL, 48000, FRAMES, &input, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_follower2_init(NULL, 48000, FRAMES, &input, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_follower_init(&first, 0, FRAMES, &input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_follower_destroy(&first);
    assert(asig_follower2_init(&second, 48000, 0, &input, NULL) == ASIG_INVALID_ARGUMENT);
    asig_follower2_destroy(&second);
    assert(asig_follower_init(&first, 48000, FRAMES + 1, &input, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_follower2_init(&second, 48000, FRAMES, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_follower_init(&first, 48000, FRAMES, &input, &allocator) == ASIG_OUT_OF_MEMORY);
    asig_follower_destroy(&first);
    assert(asig_follower2_init(&second, 48000, FRAMES, &input, &allocator) == ASIG_OUT_OF_MEMORY);
    asig_follower2_destroy(&second);
    asig_follower2_destroy(&second);
    assert(asig_follower_init(&first, 48000, FRAMES, &input, NULL) == ASIG_OK);
    assert(asig_follower2_init(&second, 48000, FRAMES, &input, NULL) == ASIG_OK);
    assert(asig_follower_set_input(&first, &first.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_follower2_set_input(&second, &second.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(first.input == &input && second.input == &input);
    asig_object_play(&first.base);
    assert(first.base.stream.active);
    asig_object_stop(&first.base);
    assert(!first.base.stream.active);
    asig_follower_destroy(&first);
    asig_follower2_destroy(&second);
}

static void test_server_and_arithmetic(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_sample input_data[16], control_data[16];
    for (int i = 0; i < 16; ++i)
    {
        input_data[i] = 0.5;
        control_data[i] = (asig_sample)(0.1 + i * 0.01);
    }

    asig_stream input, control;
    asig_stream_init(&input, 16, input_data, NULL, NULL);
    asig_stream_init(&control, 16, control_data, NULL, NULL);
    asig_follower first;
    asig_follower2 second;
    assert(asig_follower_init_from_server(&first, &server, &input, NULL) == ASIG_OK);
    assert(asig_follower2_init_from_server(&second, &server, &input, NULL) == ASIG_OK);
    assert(first.base.sr == 96000 && first.base.bufsize == 16);
    assert(second.base.sr == 96000 && second.base.bufsize == 16);
    asig_server_end_resampling(&server);
    assert(first.base.sr == 96000 && first.base.bufsize == 16);
    asig_follower_set_freq(&first, 0);
    asig_follower2_set_risetime(&second, 0);
    asig_object_set_mul(&first.base, 2);
    asig_object_set_add(&first.base, 3);
    asig_follower_process(&first);
    for (int i = 0; i < 16; ++i)
    {
        assert(first.base.data[i] == 3);
    }

    asig_object_set_mul_stream(&second.base, &control);
    asig_object_set_sub_stream(&second.base, &control);
    asig_follower2_process(&second);
    for (int i = 0; i < 16; ++i)
    {
        asig_sample expected = (asig_sample)0.5 * control_data[i] - control_data[i];
        assert(second.base.data[i] == expected);
    }

    asig_object_set_div_stream(&second.base, &control);
    asig_object_set_add(&second.base, 0);
    asig_follower2_process(&second);
    for (int i = 0; i < 16; ++i)
    {
        assert(second.base.data[i] == (asig_sample)0.5 / control_data[i]);
    }

    assert(asig_server_add(&server, &first.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &second.base.stream) == ASIG_OK);
    assert(first.base.stream.server == &server);
    asig_follower_destroy(&first);
    assert(second.base.stream.server == &server);
    asig_server_destroy(&server);
    assert(second.base.stream.server == NULL);
    asig_follower2_destroy(&second);
}

int main(void)
{
    test_limits();

    test_server_and_arithmetic();
    puts("follower and follower2 reference and lifetime tests passed");

    return 0;
}
