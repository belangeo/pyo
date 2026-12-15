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

#include "mirror.h"
#include "wrap.h"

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
    CHECK(memory != NULL && log->live > 0);
    --log->live;
    free(memory);
}

static void test_mirror_validation(void)
{
    asig_sample input[8] = {.75, .75, .75, .75, .75, .75, .75, .75};
    asig_sample replacement[8] = {-.75, -.75, -.75, -.75, -.75, -.75, -.75, -.75};
    asig_stream source, alternate, short_source, empty = {0};
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_stream_init(&alternate, 8, replacement, NULL, NULL);
    asig_stream_init(&short_source, 7, input, NULL, NULL);
    asig_mirror self = {0};
    CHECK(asig_mirror_init(NULL, 48000, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_init(&self, NAN, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_init(&self, INFINITY, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_init(&self, 48000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_init(&self, 48000, -1, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_init(&self, 48000, 8, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_init(&self, 48000, 8, &empty, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_init_from_server(&self, NULL, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_input(&self, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_input(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_min(NULL, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_min(&self, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_min_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_min_stream(&self, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_max(NULL, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_max(&self, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_max_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_max_stream(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_mirror_destroy(&self);
    asig_mirror_destroy(NULL);
    allocations log = {0};
    asig_allocator allocator = {&log, allocate, resize, release};
    for (int callback = 0; callback < 3; callback++)
    {
        asig_allocator invalid = allocator;
        if (callback == 0)
        {
            invalid.alloc = NULL;
        }
        else if (callback == 1)
        {
            invalid.realloc = NULL;
        }
        else
        {
            invalid.free = NULL;
        }

        CHECK(asig_mirror_init(&self, 48000, 8, &source, &invalid) == ASIG_INVALID_ARGUMENT);
        CHECK(log.calls == 0 && log.live == 0);
        asig_mirror_destroy(&self);
    }

    /* The constructor copies allocator callbacks before clearing its own storage. */
    self.base.allocator = allocator;
    CHECK(asig_mirror_init(&self, 48000, 8, &source, &self.base.allocator) == ASIG_OK);
    CHECK(log.calls == 1 && log.live == 1);
    CHECK(self.base.stream.object == &self && self.base.stream.process != NULL);
    CHECK(self.min == 0 && self.min_stream == NULL);
    CHECK(asig_mirror_set_min_stream(&self, &source) == ASIG_OK);
    CHECK(self.max == 1 && self.max_stream == NULL);
    CHECK(asig_mirror_set_max_stream(&self, &source) == ASIG_OK);
    void (*kernel)(asig_mirror *) = self.kernel;
    CHECK(asig_mirror_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_input(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(self.input == &source);
    CHECK(asig_mirror_set_min_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_min_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(self.min_stream == &source && self.kernel == kernel);
    CHECK(asig_mirror_set_max_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_max_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(self.max_stream == &source && self.kernel == kernel);

    CHECK(asig_mirror_set_min(&self, .5000000000000001) == ASIG_OK);
    CHECK(self.min == .5000000000000001 && self.min_stream == NULL);
    CHECK(asig_mirror_set_min_stream(&self, &source) == ASIG_OK);
    CHECK(asig_mirror_set_min_stream(&self, NULL) == ASIG_OK);
    CHECK(self.min == .5000000000000001 && self.min_stream == NULL);
    CHECK(asig_mirror_set_min_stream(&self, &self.base.stream) == ASIG_OK);
    CHECK(asig_mirror_set_max(&self, .5000000000000001) == ASIG_OK);
    CHECK(self.max == .5000000000000001 && self.max_stream == NULL);
    CHECK(asig_mirror_set_max_stream(&self, &source) == ASIG_OK);
    CHECK(asig_mirror_set_max_stream(&self, NULL) == ASIG_OK);
    CHECK(self.max == .5000000000000001 && self.max_stream == NULL);
    CHECK(asig_mirror_set_max_stream(&self, &self.base.stream) == ASIG_OK);
    /* Own-output controls are safe: each comparison reads that index before writing it. */
    self.base.stream.process(self.base.stream.object);
    CHECK(log.calls == 1);
    CHECK(asig_mirror_set_input(&self, &alternate) == ASIG_OK);
    CHECK(self.input == &alternate);
    asig_mirror_destroy(&self);
    CHECK(log.live == 0 && source.data == input && alternate.data == replacement);
    CHECK(asig_mirror_set_min(&self, 0) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_mirror_set_max(&self, 0) == ASIG_INVALID_ARGUMENT);
}

static void test_wrap_validation(void)
{
    asig_sample input[8] = {.75, .75, .75, .75, .75, .75, .75, .75};
    asig_sample replacement[8] = {-.75, -.75, -.75, -.75, -.75, -.75, -.75, -.75};
    asig_stream source, alternate, short_source, empty = {0};
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_stream_init(&alternate, 8, replacement, NULL, NULL);
    asig_stream_init(&short_source, 7, input, NULL, NULL);
    asig_wrap self = {0};
    CHECK(asig_wrap_init(NULL, 48000, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_init(&self, NAN, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_init(&self, INFINITY, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_init(&self, 48000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_init(&self, 48000, -1, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_init(&self, 48000, 8, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_init(&self, 48000, 8, &empty, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_init_from_server(&self, NULL, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_input(&self, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_input(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_min(NULL, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_min(&self, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_min_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_min_stream(&self, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_max(NULL, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_max(&self, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_max_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_max_stream(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_wrap_destroy(&self);
    asig_wrap_destroy(NULL);
    allocations log = {0};
    asig_allocator allocator = {&log, allocate, resize, release};
    for (int callback = 0; callback < 3; callback++)
    {
        asig_allocator invalid = allocator;
        if (callback == 0)
        {
            invalid.alloc = NULL;
        }
        else if (callback == 1)
        {
            invalid.realloc = NULL;
        }
        else
        {
            invalid.free = NULL;
        }

        CHECK(asig_wrap_init(&self, 48000, 8, &source, &invalid) == ASIG_INVALID_ARGUMENT);
        CHECK(log.calls == 0 && log.live == 0);
        asig_wrap_destroy(&self);
    }

    /* The constructor copies allocator callbacks before clearing its own storage. */
    self.base.allocator = allocator;
    CHECK(asig_wrap_init(&self, 48000, 8, &source, &self.base.allocator) == ASIG_OK);
    CHECK(log.calls == 1 && log.live == 1);
    CHECK(self.base.stream.object == &self && self.base.stream.process != NULL);
    CHECK(self.min == 0 && self.min_stream == NULL);
    CHECK(asig_wrap_set_min_stream(&self, &source) == ASIG_OK);
    CHECK(self.max == 1 && self.max_stream == NULL);
    CHECK(asig_wrap_set_max_stream(&self, &source) == ASIG_OK);
    void (*kernel)(asig_wrap *) = self.kernel;
    CHECK(asig_wrap_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_input(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(self.input == &source);
    CHECK(asig_wrap_set_min_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_min_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(self.min_stream == &source && self.kernel == kernel);
    CHECK(asig_wrap_set_max_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_max_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(self.max_stream == &source && self.kernel == kernel);

    CHECK(asig_wrap_set_min(&self, .5000000000000001) == ASIG_OK);
    CHECK(self.min == .5000000000000001 && self.min_stream == NULL);
    CHECK(asig_wrap_set_min_stream(&self, &source) == ASIG_OK);
    CHECK(asig_wrap_set_min_stream(&self, NULL) == ASIG_OK);
    CHECK(self.min == .5000000000000001 && self.min_stream == NULL);
    CHECK(asig_wrap_set_min_stream(&self, &self.base.stream) == ASIG_OK);
    CHECK(asig_wrap_set_max(&self, .5000000000000001) == ASIG_OK);
    CHECK(self.max == .5000000000000001 && self.max_stream == NULL);
    CHECK(asig_wrap_set_max_stream(&self, &source) == ASIG_OK);
    CHECK(asig_wrap_set_max_stream(&self, NULL) == ASIG_OK);
    CHECK(self.max == .5000000000000001 && self.max_stream == NULL);
    CHECK(asig_wrap_set_max_stream(&self, &self.base.stream) == ASIG_OK);
    /* Own-output controls are safe: each comparison reads that index before writing it. */
    self.base.stream.process(self.base.stream.object);
    CHECK(log.calls == 1);
    CHECK(asig_wrap_set_input(&self, &alternate) == ASIG_OK);
    CHECK(self.input == &alternate);
    asig_wrap_destroy(&self);
    CHECK(log.live == 0 && source.data == input && alternate.data == replacement);
    CHECK(asig_wrap_set_min(&self, 0) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_wrap_set_max(&self, 0) == ASIG_INVALID_ARGUMENT);
}

/* Invalid conversion/loop cases have defined fallbacks and recover on the next sample. */
static void test_safety(void)
{
    asig_sample input[8] = {INFINITY, -INFINITY, 1e30, -1e30, NAN, -0.0, .25, .75};
    asig_stream source;
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_mirror mirror;
    asig_wrap wrap;
    CHECK(asig_mirror_init(&mirror, 48000, 8, &source, NULL) == ASIG_OK);
    CHECK(asig_wrap_init(&wrap, 48000, 8, &source, NULL) == ASIG_OK);
    asig_mirror_process(&mirror);
    asig_wrap_process(&wrap);
    for (int i = 0; i < 5; ++i)
    {
        CHECK(isnan(mirror.base.data[i]));
        CHECK(isnan(wrap.base.data[i]));
    }

    CHECK(mirror.base.data[6] == .25 && wrap.base.data[6] == .25);
    CHECK(mirror.base.data[7] == .75 && wrap.base.data[7] == .75);
    asig_mirror_set_min(&mirror, -.5);
    asig_mirror_set_max(&mirror, INFINITY);
    input[0] = INFINITY;
    asig_mirror_process(&mirror);
    CHECK(isinf(mirror.base.data[0]));
    asig_wrap_set_min(&wrap, NAN);
    input[0] = .25;
    asig_wrap_process(&wrap);
    CHECK(wrap.base.data[0] == .25);
    asig_mirror_destroy(&mirror);
    asig_wrap_destroy(&wrap);
}

/* Effective configuration remains stable across later server changes. */
static void test_snapshots(void)
{
    asig_sample input[8] = {0};
    asig_stream source;
    asig_stream_init(&source, 8, input, NULL, NULL);
    for (int factor = -2; factor <= 2; factor += 4)
    {
        asig_server server;
        CHECK(asig_server_init(&server, NULL) == ASIG_OK);
        CHECK(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
        CHECK(asig_server_begin_resampling(&server, factor) == ASIG_OK);
        asig_mirror mirror;
        asig_wrap wrap;
        CHECK(asig_mirror_init_from_server(&mirror, &server, &source, NULL) == ASIG_OK);
        CHECK(asig_wrap_init_from_server(&wrap, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        CHECK(mirror.base.sr == (factor > 0 ? 96000 : 24000));
        CHECK(wrap.base.bufsize == (factor > 0 ? 8 : 2));
        CHECK(asig_server_add(&server, &mirror.base.stream) == ASIG_OK);
        CHECK(asig_server_add(&server, &wrap.base.stream) == ASIG_OK);
        asig_mirror_destroy(&mirror);
        CHECK(server.stream_count == 1);
        asig_server_destroy(&server);
        CHECK(wrap.base.stream.server == NULL);
        asig_wrap_destroy(&wrap);
    }
}

int main(void)
{

    test_mirror_validation();
    test_wrap_validation();
    test_safety();
    test_snapshots();

    return 0;
}
