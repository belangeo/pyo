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

#include "../src/yin.h"
#include "../src/centroid.h"
#include "../src/window.h"

/* Keep assertions active in release-configured test builds. */
#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Allocation log with deterministic failure injection. */
typedef struct
{
    int calls, fail, live;
} allocation_log;

static void *allocate(void *context, size_t size)
{
    allocation_log *log = context;
    if (++log->calls == log->fail)
    {
        return NULL;
    }

    void *memory = malloc(size);
    if (memory)
    {
        log->live++;
    }

    return memory;
}

static void *resize(void *context, void *memory, size_t size)
{
    allocation_log *log = context;
    if (++log->calls == log->fail)
    {
        return NULL;
    }

    return realloc(memory, size);
}

static void release(void *context, void *memory)
{
    allocation_log *log = context;
    assert(memory && log->live > 0);
    log->live--;
    free(memory);
}

static void test_failures(void)
{
    asig_sample input[16] = {0};
    asig_stream source;
    asig_stream_init(&source, 16, input, NULL, NULL);
    asig_yin yin = {0};
    asig_centroid centroid = {0};
    assert(asig_yin_init(NULL, 48000, 16, &source, 128, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_centroid_init(NULL, 48000, 16, &source, 128, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_init(&yin, 48000, 16, &source, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_init(&yin, 48000, 16, &source, INT_MAX, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_centroid_init(&centroid, 48000, 16, &source, INT_MAX, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_init_from_server(&yin, NULL, &source, 128, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_centroid_init_from_server(&centroid, NULL, &source, 128, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_init(&yin, NAN, 16, &source, 128, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_centroid_init(&centroid, NAN, 16, &source, 128, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_init(&yin, 48000, 17, &source, 128, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_centroid_init(&centroid, 48000, 17, &source, 128, NULL) == ASIG_INVALID_ARGUMENT);
    for (int fail = 1; fail <= 4; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_yin_init(&yin, 48000, 16, &source, 128, &allocator);
        assert(status == (fail <= 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_yin_destroy(&yin);
        asig_yin_destroy(&yin);
        assert(log.live == 0);
        log.calls = 0;
        status = asig_centroid_init(&centroid, 48000, 16, &source, 128, &allocator);
        assert(status == (fail <= 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_centroid_destroy(&centroid);
        asig_centroid_destroy(&centroid);
        assert(log.live == 0);
    }

    assert(asig_yin_init(&yin, 48000, 16, &source, 127, NULL) == ASIG_OK);
    assert(yin.winsize == 128 && yin.halfsize == 64 && !yin.base.stream.active);
    assert(asig_yin_set_tolerance(&yin, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_set_minfreq(&yin, INFINITY) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_set_maxfreq(&yin, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_set_cutoff(&yin, INFINITY) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_set_input(&yin, &yin.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_set_input(&yin, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_yin_set_input(&yin, &source) == ASIG_OK);
    assert(asig_yin_set_cutoff(&yin, -50) == ASIG_OK);
    asig_yin_process(&yin);
    assert(yin.cutoff == 1 && yin.pitch == 0);
    assert(asig_yin_set_cutoff(&yin, 50000) == ASIG_OK);
    asig_yin_process(&yin);
    assert(yin.cutoff == 24000);
    asig_yin_destroy(&yin);
    assert(asig_centroid_init(&centroid, 48000, 16, &source, 19, NULL) == ASIG_OK);
    assert(centroid.size == 32 && centroid.incount == 16);
    assert(asig_centroid_set_input(&centroid, &centroid.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_centroid_set_input(&centroid, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_centroid_set_input(&centroid, &source) == ASIG_OK);
    asig_centroid_destroy(&centroid);
    asig_yin_destroy(NULL);
    asig_centroid_destroy(NULL);
}

static void test_arithmetic(void)
{
    asig_sample input[16] = {0}, mul[16], add[16];
    asig_stream source, multiplier, offset;
    for (int i = 0; i < 16; i++)
    {
        mul[i] = i + 1;
        add[i] = i * .125;
    }

    asig_stream_init(&source, 16, input, NULL, NULL);
    asig_stream_init(&multiplier, 16, mul, NULL, NULL);
    asig_stream_init(&offset, 16, add, NULL, NULL);
    for (int m = 0; m < 3; m++)
    {
        for (int a = 0; a < 3; a++)
        {
            asig_yin yin;
            asig_centroid centroid;
            assert(asig_yin_init(&yin, 48000, 16, &source, 1024, NULL) == ASIG_OK);
            assert(asig_centroid_init(&centroid, 48000, 16, &source, 1024, NULL) == ASIG_OK);
            yin.pitch = 4;
            centroid.centroid = 4;
            for (int object = 0; object < 2; object++)
            {
                asig_object *base = object ? &centroid.base : &yin.base;
                asig_object_set_mul(base, 2);
                asig_object_set_add(base, .5);
                if (m == 1)
                {
                    asig_object_set_mul_stream(base, &multiplier);
                }
                else if (m == 2)
                {
                    asig_object_set_div_stream(base, &multiplier);
                }

                if (a == 1)
                {
                    asig_object_set_add_stream(base, &offset);
                }
                else if (a == 2)
                {
                    asig_object_set_sub_stream(base, &offset);
                }
            }

            asig_yin_process(&yin);
            asig_centroid_process(&centroid);
            for (int i = 0; i < 16; i++)
            {
                asig_sample expected = m == 2 ? 4 / mul[i] : (m == 1 ? mul[i] : 2) * 4;
                expected = a == 2 ? expected - add[i] : expected + (a == 1 ? add[i] : .5);
                assert(fabs(yin.base.data[i] - expected) < 1e-6);
                assert(fabs(centroid.base.data[i] - expected) < 1e-6);
            }

            asig_object_stop(&yin.base);
            asig_object_stop(&centroid.base);
            assert(!yin.base.stream.active && !centroid.base.stream.active);
            for (int i = 0; i < 16; i++)
            {
                assert(yin.base.data[i] == 0 && centroid.base.data[i] == 0);
            }

            asig_yin_destroy(&yin);
            asig_centroid_destroy(&centroid);
        }
    }
}

static void test_server_configuration(void)
{
    asig_server server;
    asig_sample input[32] = {0};
    asig_stream source;
    asig_stream_init(&source, 32, input, NULL, NULL);
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 16, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_yin yin;
    asig_centroid centroid;
    assert(asig_yin_init_from_server(&yin, &server, &source, 128, NULL) == ASIG_OK);
    assert(asig_centroid_init_from_server(&centroid, &server, &source, 128, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(yin.base.bufsize == 32 && yin.base.sr == 96000);
    assert(centroid.base.bufsize == 32 && centroid.base.sr == 96000);
    asig_yin_destroy(&yin);
    asig_centroid_destroy(&centroid);
    asig_server_destroy(&server);
}

int main(void)
{
    test_failures();
    test_arithmetic();
    test_server_configuration();

    puts("Yin and Centroid native tests passed.");

    return 0;
}
