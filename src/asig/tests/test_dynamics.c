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

static void *allocate(void *context, size_t size)
{
    allocations *log = context;
    if (++log->calls == log->fail)
    {
        return NULL;
    }

    void *memory = malloc(size);
    if (memory)
    {
        ++log->live;
    }

    return memory;
}

static void *resize(void *context, void *memory, size_t size)
{
    allocations *log = context;
    if (++log->calls == log->fail)
    {
        return NULL;
    }

    return realloc(memory, size);
}

static void release(void *context, void *memory)
{
    allocations *log = context;
    --log->live;
    free(memory);
}

static void test_compress_validation(void)
{
    asig_sample data[16] = {0};
    asig_stream source, short_source;
    asig_stream_init(&source, 16, data, NULL, NULL);
    asig_stream_init(&short_source, 1, data, NULL, NULL);
    asig_compress self = {0};
    for (int fail = 1; fail <= 3; ++fail)
    {
        allocations log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_compress_init(&self, 48000, 16, &source, &allocator);
        CHECK(status == (fail < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_compress_destroy(&self);
        asig_compress_destroy(&self);
        CHECK(log.live == 0);
    }

    CHECK(asig_compress_init(&self, 22050, 16, &source, NULL) == ASIG_OK);
    CHECK(asig_compress_set_lookahead(&self, 25) == ASIG_OK);
    CHECK(self.lh_size == 551 && self.lh_delay == 551);
    asig_compress_destroy(&self);
    CHECK(asig_compress_init(&self, NAN, 16, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_init(&self, 48000, 16, &short_source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_compress_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(self.base.sr == 96000 && self.base.bufsize == 16);
    CHECK(asig_compress_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_risetime_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_falltime_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_thresh_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_ratio_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_lookahead(&self, -1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_lookahead(&self, NAN) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_lookahead(&self, INFINITY) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_lookahead(&self, 26) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_compress_set_lookahead(&self, 25) == ASIG_OK);
    CHECK(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_object_play(&self.base);
    self.base.stream.process(self.base.stream.object);
    asig_object_stop(&self.base);
    CHECK(self.base.data[0] == 0);
    asig_compress_destroy(&self);
    CHECK(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_gate_validation(void)
{
    asig_sample data[16] = {0};
    asig_stream source, short_source;
    asig_stream_init(&source, 16, data, NULL, NULL);
    asig_stream_init(&short_source, 1, data, NULL, NULL);
    asig_gate self = {0};
    for (int fail = 1; fail <= 3; ++fail)
    {
        allocations log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_gate_init(&self, 48000, 16, &source, &allocator);
        CHECK(status == (fail < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_gate_destroy(&self);
        asig_gate_destroy(&self);
        CHECK(log.live == 0);
    }

    CHECK(asig_gate_init(&self, 22050, 16, &source, NULL) == ASIG_OK);
    CHECK(asig_gate_set_lookahead(&self, 25) == ASIG_OK);
    CHECK(self.lh_size == 551 && self.lh_delay == 551);
    asig_gate_destroy(&self);
    CHECK(asig_gate_init(&self, NAN, 16, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_init(&self, 48000, 16, &short_source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_gate_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(self.base.sr == 96000 && self.base.bufsize == 16);
    CHECK(asig_gate_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_set_thresh_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_set_risetime_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_set_falltime_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_set_lookahead(&self, -1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_set_lookahead(&self, NAN) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_set_lookahead(&self, INFINITY) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_set_lookahead(&self, 26) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_gate_set_lookahead(&self, 25) == ASIG_OK);
    CHECK(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_object_play(&self.base);
    self.base.stream.process(self.base.stream.object);
    asig_object_stop(&self.base);
    CHECK(self.base.data[0] == 0);
    asig_gate_destroy(&self);
    CHECK(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_balance_validation(void)
{
    asig_sample data[16] = {0};
    asig_stream source, short_source;
    asig_stream_init(&source, 16, data, NULL, NULL);
    asig_stream_init(&short_source, 1, data, NULL, NULL);
    asig_balance self = {0};
    for (int fail = 1; fail <= 2; ++fail)
    {
        allocations log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_balance_init(&self, 48000, 16, &source, &source, &allocator);
        CHECK(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_balance_destroy(&self);
        asig_balance_destroy(&self);
        CHECK(log.live == 0);
    }

    CHECK(asig_balance_init(&self, NAN, 16, &source, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_balance_init(&self, 48000, 16, &short_source, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_balance_init_from_server(&self, &server, &source, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(self.base.sr == 96000 && self.base.bufsize == 16);
    CHECK(asig_balance_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_balance_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_balance_set_freq_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_object_play(&self.base);
    self.base.stream.process(self.base.stream.object);
    asig_object_stop(&self.base);
    CHECK(self.base.data[0] == 0);
    asig_balance_destroy(&self);
    CHECK(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_expand_validation(void)
{
    asig_sample data[16] = {0};
    asig_stream source, short_source;
    asig_stream_init(&source, 16, data, NULL, NULL);
    asig_stream_init(&short_source, 1, data, NULL, NULL);
    asig_expand self = {0};
    for (int fail = 1; fail <= 3; ++fail)
    {
        allocations log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_expand_init(&self, 48000, 16, &source, &allocator);
        CHECK(status == (fail < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_expand_destroy(&self);
        asig_expand_destroy(&self);
        CHECK(log.live == 0);
    }

    CHECK(asig_expand_init(&self, 22050, 16, &source, NULL) == ASIG_OK);
    CHECK(asig_expand_set_lookahead(&self, 25) == ASIG_OK);
    CHECK(self.lh_size == 551 && self.lh_delay == 551);
    asig_expand_destroy(&self);
    CHECK(asig_expand_init(&self, NAN, 16, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_init(&self, 48000, 16, &short_source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_expand_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(self.base.sr == 96000 && self.base.bufsize == 16);
    CHECK(asig_expand_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_risetime_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_falltime_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_upthresh_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_downthresh_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_ratio_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_lookahead(&self, -1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_lookahead(&self, NAN) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_lookahead(&self, INFINITY) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_lookahead(&self, 26) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_expand_set_lookahead(&self, 25) == ASIG_OK);
    CHECK(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_object_play(&self.base);
    self.base.stream.process(self.base.stream.object);
    asig_object_stop(&self.base);
    CHECK(self.base.data[0] == 0);
    asig_expand_destroy(&self);
    CHECK(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{

    test_compress_validation();

    test_gate_validation();

    test_balance_validation();

    test_expand_validation();

    return 0;
}
