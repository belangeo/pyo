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

#include "../src/disto.h"

/* Keep assertions active in release-configured builds. */
#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Independent allocator failure injection and live-allocation accounting. */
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

static void test_invalid_and_failures(void)
{
    asig_sample input[8] = {0};
    asig_stream source, short_source, empty = {0};
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_stream_init(&short_source, 7, input, NULL, NULL);
    asig_disto self = {0};
    assert(asig_disto_init(NULL, 48000, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_init(&self, 0, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_init(&self, NAN, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_init(&self, 48000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_init(&self, 48000, -1, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_init(&self, 48000, 9, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_init(&self, 48000, 8, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_init_from_server(&self, NULL, &source, NULL) == ASIG_INVALID_ARGUMENT);
    for (int fail = 1; fail <= 2; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_disto_init(&self, 48000, 8, &source, &allocator);
        assert(status == (fail == 1 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_disto_destroy(&self);
        asig_disto_destroy(&self);
        assert(!log.live);
    }

    asig_allocator bad = {0};
    assert(asig_disto_init(&self, 48000, 8, &source, &bad) == ASIG_INVALID_ARGUMENT);
    asig_disto_destroy(&self);
    assert(asig_disto_init(&self, 48000, 8, &source, NULL) == ASIG_OK);
    assert(asig_disto_set_input(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_input(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(self.input == &source);
    assert(asig_disto_set_drive(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_slope(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_drive_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_slope_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_drive_stream(&self, &source) == ASIG_OK);
    assert(asig_disto_set_slope_stream(&self, &source) == ASIG_OK);
    void (*kernel)(asig_disto *) = self.kernel;
    assert(asig_disto_set_drive_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_slope_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_drive_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_slope_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_drive_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_disto_set_slope_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(self.drive_stream == &source && self.slope_stream == &source && self.kernel == kernel);
    assert(asig_disto_set_drive(&self, .7500000000000001) == ASIG_OK);
    assert(asig_disto_set_slope(&self, .5000000000000001) == ASIG_OK);
    assert(asig_disto_set_drive_stream(&self, &source) == ASIG_OK);
    assert(asig_disto_set_slope_stream(&self, &source) == ASIG_OK);
    assert(asig_disto_set_drive_stream(&self, NULL) == ASIG_OK);
    assert(asig_disto_set_slope_stream(&self, NULL) == ASIG_OK);
    assert(self.drive == .7500000000000001 && self.slope == .5000000000000001);
    asig_disto_destroy(&self);
    asig_disto_destroy(NULL);
}

static void test_configuration_snapshot(void)
{
    asig_sample input[16] = {0};
    asig_stream source;
    asig_stream_init(&source, 16, input, NULL, NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_disto self;
    assert(asig_disto_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 16);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(server.stream_count == 1);
    asig_disto_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{

    test_invalid_and_failures();
    test_configuration_snapshot();
    puts("Disto native tests passed.");

    return 0;
}
