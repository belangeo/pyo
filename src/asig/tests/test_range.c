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

#include "../src/clip.h"
#include "../src/min.h"
#include "../src/max.h"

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

static void test_clip_validation(void)
{
    asig_sample input[8] = {.75, .75, .75, .75, .75, .75, .75, .75};
    asig_sample replacement[8] = {-.75, -.75, -.75, -.75, -.75, -.75, -.75, -.75};
    asig_stream source, alternate, short_source, empty = {0};
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_stream_init(&alternate, 8, replacement, NULL, NULL);
    asig_stream_init(&short_source, 7, input, NULL, NULL);
    asig_clip self = {0};
    CHECK(asig_clip_init(NULL, 48000, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_init(&self, NAN, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_init(&self, INFINITY, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_init(&self, 48000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_init(&self, 48000, -1, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_init(&self, 48000, 8, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_init(&self, 48000, 8, &empty, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_init_from_server(&self, NULL, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_input(&self, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_input(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_min(NULL, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_min(&self, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_min_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_min_stream(&self, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_max(NULL, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_max(&self, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_max_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_max_stream(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_clip_destroy(&self);
    asig_clip_destroy(NULL);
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

        CHECK(asig_clip_init(&self, 48000, 8, &source, &invalid) == ASIG_INVALID_ARGUMENT);
        CHECK(log.calls == 0 && log.live == 0);
        asig_clip_destroy(&self);
    }

    /* The constructor copies allocator callbacks before clearing its own storage. */
    self.base.allocator = allocator;
    CHECK(asig_clip_init(&self, 48000, 8, &source, &self.base.allocator) == ASIG_OK);
    CHECK(log.calls == 1 && log.live == 1);
    CHECK(self.base.stream.object == &self && self.base.stream.process != NULL);
    CHECK(self.min == -1 && self.min_stream == NULL);
    CHECK(asig_clip_set_min_stream(&self, &source) == ASIG_OK);
    CHECK(self.max == 1 && self.max_stream == NULL);
    CHECK(asig_clip_set_max_stream(&self, &source) == ASIG_OK);
    void (*kernel)(asig_clip *) = self.kernel;
    CHECK(asig_clip_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_input(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(self.input == &source);
    CHECK(asig_clip_set_min_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_min_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(self.min_stream == &source && self.kernel == kernel);
    CHECK(asig_clip_set_max_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_max_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(self.max_stream == &source && self.kernel == kernel);

    CHECK(asig_clip_set_min(&self, .5000000000000001) == ASIG_OK);
    CHECK(self.min == .5000000000000001 && self.min_stream == NULL);
    CHECK(asig_clip_set_min_stream(&self, &source) == ASIG_OK);
    CHECK(asig_clip_set_min_stream(&self, NULL) == ASIG_OK);
    CHECK(self.min == .5000000000000001 && self.min_stream == NULL);
    CHECK(asig_clip_set_min_stream(&self, &self.base.stream) == ASIG_OK);
    CHECK(asig_clip_set_max(&self, .5000000000000001) == ASIG_OK);
    CHECK(self.max == .5000000000000001 && self.max_stream == NULL);
    CHECK(asig_clip_set_max_stream(&self, &source) == ASIG_OK);
    CHECK(asig_clip_set_max_stream(&self, NULL) == ASIG_OK);
    CHECK(self.max == .5000000000000001 && self.max_stream == NULL);
    CHECK(asig_clip_set_max_stream(&self, &self.base.stream) == ASIG_OK);
    /* Own-output controls are safe: each comparison reads that index before writing it. */
    self.base.stream.process(self.base.stream.object);
    CHECK(log.calls == 1);
    CHECK(asig_clip_set_input(&self, &alternate) == ASIG_OK);
    CHECK(self.input == &alternate);
    asig_clip_destroy(&self);
    CHECK(log.live == 0 && source.data == input && alternate.data == replacement);
    CHECK(asig_clip_set_min(&self, 0) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_clip_set_max(&self, 0) == ASIG_INVALID_ARGUMENT);
}

static void test_min_validation(void)
{
    asig_sample input[8] = {.75, .75, .75, .75, .75, .75, .75, .75};
    asig_sample replacement[8] = {-.75, -.75, -.75, -.75, -.75, -.75, -.75, -.75};
    asig_stream source, alternate, short_source, empty = {0};
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_stream_init(&alternate, 8, replacement, NULL, NULL);
    asig_stream_init(&short_source, 7, input, NULL, NULL);
    asig_min self = {0};
    CHECK(asig_min_init(NULL, 48000, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_init(&self, NAN, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_init(&self, INFINITY, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_init(&self, 48000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_init(&self, 48000, -1, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_init(&self, 48000, 8, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_init(&self, 48000, 8, &empty, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_init_from_server(&self, NULL, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_input(&self, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_input(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_comp(NULL, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_comp(&self, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_comp_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_comp_stream(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_min_destroy(&self);
    asig_min_destroy(NULL);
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

        CHECK(asig_min_init(&self, 48000, 8, &source, &invalid) == ASIG_INVALID_ARGUMENT);
        CHECK(log.calls == 0 && log.live == 0);
        asig_min_destroy(&self);
    }

    /* The constructor copies allocator callbacks before clearing its own storage. */
    self.base.allocator = allocator;
    CHECK(asig_min_init(&self, 48000, 8, &source, &self.base.allocator) == ASIG_OK);
    CHECK(log.calls == 1 && log.live == 1);
    CHECK(self.base.stream.object == &self && self.base.stream.process != NULL);
    CHECK(self.comp == 0.5 && self.comp_stream == NULL);
    CHECK(asig_min_set_comp_stream(&self, &source) == ASIG_OK);
    void (*kernel)(asig_min *) = self.kernel;
    CHECK(asig_min_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_input(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(self.input == &source);
    CHECK(asig_min_set_comp_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_min_set_comp_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(self.comp_stream == &source && self.kernel == kernel);

    CHECK(asig_min_set_comp(&self, .5000000000000001) == ASIG_OK);
    CHECK(self.comp == .5000000000000001 && self.comp_stream == NULL);
    CHECK(asig_min_set_comp_stream(&self, &source) == ASIG_OK);
    CHECK(asig_min_set_comp_stream(&self, NULL) == ASIG_OK);
    CHECK(self.comp == .5000000000000001 && self.comp_stream == NULL);
    CHECK(asig_min_set_comp_stream(&self, &self.base.stream) == ASIG_OK);
    /* Own-output controls are safe: each comparison reads that index before writing it. */
    self.base.stream.process(self.base.stream.object);
    CHECK(log.calls == 1);
    CHECK(asig_min_set_input(&self, &alternate) == ASIG_OK);
    CHECK(self.input == &alternate);
    asig_min_destroy(&self);
    CHECK(log.live == 0 && source.data == input && alternate.data == replacement);
    CHECK(asig_min_set_comp(&self, 0) == ASIG_INVALID_ARGUMENT);
}

static void test_max_validation(void)
{
    asig_sample input[8] = {.75, .75, .75, .75, .75, .75, .75, .75};
    asig_sample replacement[8] = {-.75, -.75, -.75, -.75, -.75, -.75, -.75, -.75};
    asig_stream source, alternate, short_source, empty = {0};
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_stream_init(&alternate, 8, replacement, NULL, NULL);
    asig_stream_init(&short_source, 7, input, NULL, NULL);
    asig_max self = {0};
    CHECK(asig_max_init(NULL, 48000, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_init(&self, NAN, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_init(&self, INFINITY, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_init(&self, 48000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_init(&self, 48000, -1, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_init(&self, 48000, 8, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_init(&self, 48000, 8, &empty, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_init_from_server(&self, NULL, &source, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_input(&self, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_input(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_comp(NULL, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_comp(&self, 1) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_comp_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_comp_stream(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_max_destroy(&self);
    asig_max_destroy(NULL);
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

        CHECK(asig_max_init(&self, 48000, 8, &source, &invalid) == ASIG_INVALID_ARGUMENT);
        CHECK(log.calls == 0 && log.live == 0);
        asig_max_destroy(&self);
    }

    /* The constructor copies allocator callbacks before clearing its own storage. */
    self.base.allocator = allocator;
    CHECK(asig_max_init(&self, 48000, 8, &source, &self.base.allocator) == ASIG_OK);
    CHECK(log.calls == 1 && log.live == 1);
    CHECK(self.base.stream.object == &self && self.base.stream.process != NULL);
    CHECK(self.comp == 0.5 && self.comp_stream == NULL);
    CHECK(asig_max_set_comp_stream(&self, &source) == ASIG_OK);
    void (*kernel)(asig_max *) = self.kernel;
    CHECK(asig_max_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_input(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(self.input == &source);
    CHECK(asig_max_set_comp_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_max_set_comp_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    CHECK(self.comp_stream == &source && self.kernel == kernel);

    CHECK(asig_max_set_comp(&self, .5000000000000001) == ASIG_OK);
    CHECK(self.comp == .5000000000000001 && self.comp_stream == NULL);
    CHECK(asig_max_set_comp_stream(&self, &source) == ASIG_OK);
    CHECK(asig_max_set_comp_stream(&self, NULL) == ASIG_OK);
    CHECK(self.comp == .5000000000000001 && self.comp_stream == NULL);
    CHECK(asig_max_set_comp_stream(&self, &self.base.stream) == ASIG_OK);
    /* Own-output controls are safe: each comparison reads that index before writing it. */
    self.base.stream.process(self.base.stream.object);
    CHECK(log.calls == 1);
    CHECK(asig_max_set_input(&self, &alternate) == ASIG_OK);
    CHECK(self.input == &alternate);
    asig_max_destroy(&self);
    CHECK(log.live == 0 && source.data == input && alternate.data == replacement);
    CHECK(asig_max_set_comp(&self, 0) == ASIG_INVALID_ARGUMENT);
}

static void test_snapshots_and_scheduling(void)
{
    asig_sample input[8] = {.75, .75, .75, .75, .75, .75, .75, .75};
    asig_stream source;
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_clip clip;
    asig_min min;
    asig_max max;
    CHECK(asig_clip_init_from_server(&clip, &server, &source, NULL) == ASIG_OK);
    CHECK(asig_min_init_from_server(&min, &server, &source, NULL) == ASIG_OK);
    CHECK(asig_max_init_from_server(&max, &server, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    /* Common state points to each concrete processor and retains its effective configuration. */
    asig_object *objects[] = {&clip.base, &min.base, &max.base};
    for (int object = 0; object < 3; object++)
    {
        asig_object *base = objects[object];
        CHECK(base->sr == 96000 && base->bufsize == 8);
        CHECK(asig_server_add(&server, &base->stream) == ASIG_OK);
        asig_stream_start(&base->stream, 1, 2, 0, 0);
        CHECK(!base->stream.active && base->stream.buffer_count_wait == 1);
    }

    float output[4];
    asig_server_process(&server, output, NULL, NULL);
    for (int object = 0; object < 3; object++)
    {
        CHECK(objects[object]->stream.active && objects[object]->data[0] == 0);
    }

    asig_server_process(&server, output, NULL, NULL);
    CHECK(clip.base.data[0] == .75 && min.base.data[0] == .5 && max.base.data[0] == .75);
    for (int object = 0; object < 3; object++)
    {
        CHECK(objects[object]->stream.active && objects[object]->stream.buffer_count == 1);
    }

    asig_server_process(&server, output, NULL, NULL);
    for (int object = 0; object < 3; object++)
    {
        asig_object *base = objects[object];
        CHECK(!base->stream.active && !base->stream.duration && !base->stream.buffer_count);
        for (int i = 0; i < base->bufsize; i++)
        {
            CHECK(base->data[i] == 0);
        }

        asig_object_play(base);
        CHECK(base->stream.active);
    }

    for (int i = 0; i < 8; i++)
    {
        input[i] = -.75;
    }

    asig_server_process(&server, output, NULL, NULL);
    CHECK(clip.base.data[0] == -.75 && min.base.data[0] == -.75 && max.base.data[0] == .5);
    for (int object = 0; object < 3; object++)
    {
        asig_object_out(objects[object], 0);
        CHECK(objects[object]->stream.todac);
    }

    asig_server_process(&server, output, NULL, NULL);
    asig_object_stop(&clip.base);
    CHECK(!clip.base.stream.active && clip.base.data[0] == 0);
    CHECK(min.base.stream.active && max.base.stream.active);
    asig_clip_destroy(&clip);
    CHECK(server.stream_count == 2);
    /* Server destruction detaches its borrowers before they release their own output storage. */
    asig_server_destroy(&server);
    CHECK(min.base.stream.server == NULL && max.base.stream.server == NULL);
    asig_min_destroy(&min);
    asig_max_destroy(&max);
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, -2) == ASIG_OK);
    CHECK(asig_clip_init_from_server(&clip, &server, &source, NULL) == ASIG_OK);
    CHECK(asig_min_init_from_server(&min, &server, &source, NULL) == ASIG_OK);
    CHECK(asig_max_init_from_server(&max, &server, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    for (int object = 0; object < 3; object++)
    {
        CHECK(objects[object]->sr == 24000 && objects[object]->bufsize == 2);
    }

    asig_clip_destroy(&clip);
    asig_min_destroy(&min);
    asig_max_destroy(&max);
    asig_server_destroy(&server);
}

int main(void)
{

    test_clip_validation();
    test_min_validation();
    test_max_validation();
    test_snapshots_and_scheduling();

    return 0;
}
