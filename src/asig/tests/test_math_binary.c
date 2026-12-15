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

#include "../src/math_pow.h"
#include "../src/math_atan2.h"
#include "../src/math_div.h"
#include "../src/math_sub.h"

/* Keep assertions enabled for release-configured builds. */
#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Failure injection and independent live-allocation accounting. */
typedef struct
{
    int calls, fail, live;
} allocation_log;

static void *allocate(void *context, size_t bytes)
{
    allocation_log *log = context;
    if (++log->calls == log->fail)
    {
        return NULL;
    }

    void *memory = malloc(bytes);
    if (memory)
    {
        log->live++;
    }

    return memory;
}

static void *resize(void *context, void *memory, size_t bytes)
{
    allocation_log *log = context;
    if (++log->calls == log->fail)
    {
        return NULL;
    }

    return realloc(memory, bytes);
}

static void release(void *context, void *memory)
{
    allocation_log *log = context;
    assert(memory && log->live > 0);
    log->live--;
    free(memory);
}

/* Expected arithmetic evaluated independently from the native dispatch table. */

static void test_pow_validation(void)
{
    asig_math_pow self = {0};
    assert(asig_math_pow_init(NULL, 48000, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_init(&self, 0, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_init(&self, NAN, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_init(&self, 48000, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_init(&self, 48000, -1, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_init_from_server(&self, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_set_base(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_set_exponent(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_set_base_stream(NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_set_exponent_stream(NULL, NULL) == ASIG_INVALID_ARGUMENT);
    for (int fail = 1; fail < 3; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_math_pow_init(&self, 48000, 4, &allocator);
        assert(status == (fail == 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_math_pow_destroy(&self);
        asig_math_pow_destroy(&self);
        assert(!log.live);
    }

    asig_allocator invalid = {0};
    assert(asig_math_pow_init(&self, 48000, 4, &invalid) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_init(&self, 48000, 4, NULL) == ASIG_OK);
    asig_sample data[4] = {1, 2, 3, 4};
    asig_stream good, short_source, empty = {0};
    asig_stream_init(&good, 4, data, NULL, NULL);
    asig_stream_init(&short_source, 3, data, NULL, NULL);
    assert(asig_math_pow_set_base_stream(&self, &good) == ASIG_OK);
    assert(asig_math_pow_set_exponent_stream(&self, &good) == ASIG_OK);
    void (*kernel)(asig_math_pow *) = self.kernel;
    assert(asig_math_pow_set_base_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_set_exponent_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_set_base_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_set_exponent_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_set_base_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_pow_set_exponent_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(self.base_stream == &good && self.exponent_stream == &good && self.kernel == kernel);
    asig_math_pow_destroy(&self);
    asig_math_pow_destroy(NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    assert(asig_math_pow_init_from_server(&self, &server, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 8);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(server.stream_count == 1);
    asig_object_play(&self.base);
    assert(self.base.stream.active);
    self.base.stream.process(self.base.stream.object);
    asig_object_out(&self.base, 0);
    assert(self.base.stream.todac);
    asig_math_pow_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_atan2_validation(void)
{
    asig_math_atan2 self = {0};
    assert(asig_math_atan2_init(NULL, 48000, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_init(&self, 0, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_init(&self, NAN, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_init(&self, 48000, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_init(&self, 48000, -1, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_init_from_server(&self, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_set_b(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_set_a(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_set_b_stream(NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_set_a_stream(NULL, NULL) == ASIG_INVALID_ARGUMENT);
    for (int fail = 1; fail < 3; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_math_atan2_init(&self, 48000, 4, &allocator);
        assert(status == (fail == 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_math_atan2_destroy(&self);
        asig_math_atan2_destroy(&self);
        assert(!log.live);
    }

    asig_allocator invalid = {0};
    assert(asig_math_atan2_init(&self, 48000, 4, &invalid) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_init(&self, 48000, 4, NULL) == ASIG_OK);
    asig_sample data[4] = {1, 2, 3, 4};
    asig_stream good, short_source, empty = {0};
    asig_stream_init(&good, 4, data, NULL, NULL);
    asig_stream_init(&short_source, 3, data, NULL, NULL);
    assert(asig_math_atan2_set_b_stream(&self, &good) == ASIG_OK);
    assert(asig_math_atan2_set_a_stream(&self, &good) == ASIG_OK);
    void (*kernel)(asig_math_atan2 *) = self.kernel;
    assert(asig_math_atan2_set_b_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_set_a_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_set_b_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_set_a_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_set_b_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_atan2_set_a_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(self.b_stream == &good && self.a_stream == &good && self.kernel == kernel);
    asig_math_atan2_destroy(&self);
    asig_math_atan2_destroy(NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    assert(asig_math_atan2_init_from_server(&self, &server, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 8);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(server.stream_count == 1);
    asig_object_play(&self.base);
    assert(self.base.stream.active);
    self.base.stream.process(self.base.stream.object);
    asig_object_out(&self.base, 0);
    assert(self.base.stream.todac);
    asig_math_atan2_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_div_validation(void)
{
    asig_math_div self = {0};
    assert(asig_math_div_init(NULL, 48000, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_init(&self, 0, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_init(&self, NAN, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_init(&self, 48000, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_init(&self, 48000, -1, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_init_from_server(&self, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_set_a(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_set_b(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_set_a_stream(NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_set_b_stream(NULL, NULL) == ASIG_INVALID_ARGUMENT);
    for (int fail = 1; fail < 3; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_math_div_init(&self, 48000, 4, &allocator);
        assert(status == (fail == 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_math_div_destroy(&self);
        asig_math_div_destroy(&self);
        assert(!log.live);
    }

    asig_allocator invalid = {0};
    assert(asig_math_div_init(&self, 48000, 4, &invalid) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_init(&self, 48000, 4, NULL) == ASIG_OK);
    asig_sample data[4] = {1, 2, 3, 4};
    asig_stream good, short_source, empty = {0};
    asig_stream_init(&good, 4, data, NULL, NULL);
    asig_stream_init(&short_source, 3, data, NULL, NULL);
    assert(asig_math_div_set_a_stream(&self, &good) == ASIG_OK);
    assert(asig_math_div_set_b_stream(&self, &good) == ASIG_OK);
    void (*kernel)(asig_math_div *) = self.kernel;
    assert(asig_math_div_set_a_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_set_b_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_set_a_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_set_b_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_set_a_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_div_set_b_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(self.a_stream == &good && self.b_stream == &good && self.kernel == kernel);
    asig_math_div_destroy(&self);
    asig_math_div_destroy(NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    assert(asig_math_div_init_from_server(&self, &server, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 8);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(server.stream_count == 1);
    asig_object_play(&self.base);
    assert(self.base.stream.active);
    self.base.stream.process(self.base.stream.object);
    asig_object_out(&self.base, 0);
    assert(self.base.stream.todac);
    asig_math_div_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_sub_validation(void)
{
    asig_math_sub self = {0};
    assert(asig_math_sub_init(NULL, 48000, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_init(&self, 0, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_init(&self, NAN, 4, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_init(&self, 48000, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_init(&self, 48000, -1, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_init_from_server(&self, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_set_a(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_set_b(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_set_a_stream(NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_set_b_stream(NULL, NULL) == ASIG_INVALID_ARGUMENT);
    for (int fail = 1; fail < 3; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_math_sub_init(&self, 48000, 4, &allocator);
        assert(status == (fail == 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_math_sub_destroy(&self);
        asig_math_sub_destroy(&self);
        assert(!log.live);
    }

    asig_allocator invalid = {0};
    assert(asig_math_sub_init(&self, 48000, 4, &invalid) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_init(&self, 48000, 4, NULL) == ASIG_OK);
    asig_sample data[4] = {1, 2, 3, 4};
    asig_stream good, short_source, empty = {0};
    asig_stream_init(&good, 4, data, NULL, NULL);
    asig_stream_init(&short_source, 3, data, NULL, NULL);
    assert(asig_math_sub_set_a_stream(&self, &good) == ASIG_OK);
    assert(asig_math_sub_set_b_stream(&self, &good) == ASIG_OK);
    void (*kernel)(asig_math_sub *) = self.kernel;
    assert(asig_math_sub_set_a_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_set_b_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_set_a_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_set_b_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_set_a_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_math_sub_set_b_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(self.a_stream == &good && self.b_stream == &good && self.kernel == kernel);
    asig_math_sub_destroy(&self);
    asig_math_sub_destroy(NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    assert(asig_math_sub_init_from_server(&self, &server, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 8);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(server.stream_count == 1);
    asig_object_play(&self.base);
    assert(self.base.stream.active);
    self.base.stream.process(self.base.stream.object);
    asig_object_out(&self.base, 0);
    assert(self.base.stream.todac);
    asig_math_sub_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{

    test_pow_validation();

    test_atan2_validation();

    test_div_validation();

    test_sub_validation();
    puts("Binary math native tests passed.");

    return 0;
}
