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
#define CHECK(c) \
    do \
    { \
        if (!(c)) \
        { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); \
            exit(1); \
        } \
    } while (0)

/* Sample type selected for the standalone test configuration. */
typedef asig_sample sample;

/* Track allocator calls, live allocations and injected failures. */
typedef struct
{
    int calls, frees, live, fail;
} allocations;

static void *test_alloc(void *context, size_t bytes)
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

static void *test_realloc(void *context, void *p, size_t bytes)
{
    allocations *a = context;
    if (++a->calls == a->fail)
        return NULL;
    CHECK(p != NULL);
    return realloc(p, bytes);
}

static void test_free(void *context, void *p)
{
    allocations *a = context;
    CHECK(p != NULL && a->live > 0);
    --a->live;
    ++a->frees;
    free(p);
}

static void test_server_lifecycle(void)
{
    allocations log = {0};
    asig_allocator a = {&log, test_alloc, test_realloc, test_free};
    asig_server s = {0};
    asig_stream streams[18];
    int i, calls;
    sample *scratch;
    asig_stream **registry;
    CHECK(asig_server_init(NULL, NULL) == ASIG_INVALID_ARGUMENT);
    for (i = 0; i < 3; ++i)
    {
        asig_allocator bad = a;
        if (i == 0)
            bad.alloc = NULL;
        if (i == 1)
            bad.realloc = NULL;
        if (i == 2)
            bad.free = NULL;
        CHECK(asig_server_init(&s, &bad) == ASIG_INVALID_ARGUMENT);
        asig_server_destroy(&s);
    }

    CHECK(asig_server_configure(NULL, 48000, 64, 2) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_configure(&s, 48000, 64, 2) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_reserve(NULL, 0) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_reserve(&s, 0) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_add(&s, streams) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_init(&s, &a) == ASIG_OK);
    memset(&a, 0, sizeof(a)); /* Allocator callbacks/context were copied. */
    CHECK(log.calls == 0 && s.amp == 1);
    s.stream_count = INT_MAX;
    CHECK(asig_server_add(&s, streams) == ASIG_INVALID_ARGUMENT);
    s.stream_count = 0;
    CHECK(asig_server_configure(&s, 0, 64, 2) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_configure(&s, NAN, 64, 2) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_configure(&s, INFINITY, 64, 2) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_configure(&s, (double)INT_MAX + 1, 64, 2) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_configure(&s, 48000, 0, 2) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_configure(&s, 48000, 64, 0) == ASIG_INVALID_ARGUMENT);
    log.fail = log.calls + 1;
    CHECK(asig_server_configure(&s, 48000, INT_MAX, INT_MAX) ==
        (sizeof(size_t) == 4 || sizeof(sample) == 8 ? ASIG_INVALID_ARGUMENT : ASIG_OUT_OF_MEMORY));
    log.fail = 0;
    log.fail = log.calls + 1;
    CHECK(asig_server_configure(&s, 48000, 64, 2) == ASIG_OUT_OF_MEMORY);
    log.fail = 0;
    CHECK(asig_server_configure(&s, 48000, 64, 2) == ASIG_OK);
    scratch = s.mix_buffer;
    log.fail = log.calls + 1;
    CHECK(asig_server_configure(&s, 44100, 127, 3) == ASIG_OUT_OF_MEMORY);
    CHECK(s.mix_buffer == scratch && s.buffer_size == 64 && s.sampling_rate == 48000);
    log.fail = 0;
    CHECK(asig_server_configure(&s, 44100, 127, 3) == ASIG_OK);
    CHECK(s.time_step == 220);
    CHECK(asig_server_reserve(&s, SIZE_MAX) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_reserve(&s, 0) == ASIG_OK);
    log.fail = log.calls + 1;
    CHECK(asig_server_reserve(&s, 1) == ASIG_OUT_OF_MEMORY);
    log.fail = 0;
    CHECK(asig_server_reserve(&s, 1) == ASIG_OK);
    registry = s.streams;
    log.fail = log.calls + 1;
    CHECK(asig_server_reserve(&s, 16) == ASIG_OUT_OF_MEMORY);
    CHECK(s.streams == registry && s.capacity == 1);
    log.fail = 0;
    for (i = 0; i < 18; ++i)
    {
        asig_stream_init(&streams[i], 0, NULL, NULL, NULL);
        streams[i].sid = asig_server_new_stream_id(&s);
        CHECK(streams[i].sid == i + 1);
    }

    CHECK(asig_server_add(NULL, streams) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_add(&s, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_add(&s, streams) == ASIG_OK);
    CHECK(asig_server_add(&s, streams) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_configure(&s, 44100, 127, 3) == ASIG_INVALID_ARGUMENT);
    log.fail = log.calls + 1;
    CHECK(asig_server_add(&s, streams + 1) == ASIG_OUT_OF_MEMORY);
    CHECK(s.stream_count == 1);
    log.fail = 0;
    for (i = 1; i < 17; ++i) CHECK(asig_server_add(&s, streams + i) == ASIG_OK);
    CHECK(s.stream_count == 17 && s.capacity >= 17);
    CHECK(asig_server_remove(&s, streams + 17) == 0);
    CHECK(asig_server_move_before(&s, streams, streams + 17) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_move_before(&s, streams + 17, streams) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_server_move_before(&s, streams + 2, streams) == ASIG_OK);
    CHECK(s.streams[0] == streams + 2 && s.streams[1] == streams);
    CHECK(asig_server_move_before(&s, streams + 2, streams + 3) == ASIG_OK);
    CHECK(s.streams[0] == streams && s.streams[2] == streams + 2);
    CHECK(asig_server_move_before(&s, streams, streams) == ASIG_OK);
    CHECK(s.streams[s.stream_count - 1] == streams);
    CHECK(asig_server_remove(&s, streams + 16) == 1);
    calls = log.calls;
    CHECK(asig_server_reserve(&s, 0) == ASIG_OK && log.calls == calls);
    asig_server_clear(&s);
    CHECK(s.stream_count == 0 && asig_server_new_stream_id(&s) == 19);
    CHECK(asig_server_configure(&s, 1, 1, 1) == ASIG_OK && s.time_step == 1);
    s.next_stream_id = INT_MAX;
    CHECK(asig_server_new_stream_id(&s) == -1);
    asig_server_destroy(&s);
    CHECK(log.live == 0);
    asig_server_destroy(&s);
    asig_server_destroy(NULL);
}

/* Forward declaration for node. */
typedef struct node node;

/* Synthetic stream owner used to exercise renderer callbacks and mutations. */
struct node
{
    asig_stream stream;
    sample data[16], value;
    int calls, retained, released, expiries, action;
    asig_server *server;
    node *other;
};

static void process_node(void *object)
{
    node *n = object;
    int j;
    ++n->calls;
    for (j = 0; j < n->stream.bufsize; ++j) n->data[j] = n->value;
    if (n->calls == 1)
    {
        if (n->action == 1)
            CHECK(asig_server_remove(n->server, &n->stream));
        if (n->action == 2)
            CHECK(asig_server_add(n->server, &n->other->stream) == ASIG_OK);
        if (n->action == 3)
            CHECK(asig_server_move_before(n->server, &n->other->stream, &n->stream) == ASIG_OK);
    }
}

static void retain_node(void *object)
{
    ++((node *)object)->retained;
}

static void release_node(void *object)
{
    ++((node *)object)->released;
}

static void expire_node(void *object)
{
    node *n = object;
    ++n->expiries;
    /* Tail behavior: host stop hook keeps activity/routing and data intact. */
    n->stream.duration = 99;
    n->stream.buffer_count = 99;
}

static void node_init(node *n, sample value)
{
    memset(n, 0, sizeof(*n));
    n->value = value;
    asig_stream_init(&n->stream, 4, n->data, process_node, n);
    n->stream.retain = retain_node;
    n->stream.release = release_node;
    asig_stream_start(&n->stream, 0, 0, 0, 1);
}

static void test_stream(void)
{
    node n;
    node_init(&n, 1);
    n.data[0] = 5;
    asig_stream_start(&n.stream, 2, 2, 1, 1);
    CHECK(n.data[0] == 0 && !n.stream.active && n.stream.chnl == 1);
    asig_stream_increment_wait(&n.stream);
    CHECK(!n.stream.active && n.stream.buffer_count == 1);
    asig_stream_increment_wait(&n.stream);
    CHECK(n.stream.active && !n.stream.buffer_count_wait && !n.stream.buffer_count);
    CHECK(!asig_stream_increment_duration(&n.stream));
    n.data[0] = 1;
    CHECK(asig_stream_increment_duration(&n.stream));
    CHECK(!n.stream.active && !n.stream.todac && !n.data[0]);
    CHECK(!n.stream.duration && !n.stream.buffer_count);
    n.stream.on_duration = expire_node;
    asig_stream_start(&n.stream, 0, 1, 1, 1);
    n.data[0] = 3;
    CHECK(asig_stream_increment_duration(&n.stream));
    CHECK(n.expiries == 1 && n.stream.active && n.data[0] == 3);
    CHECK(!n.stream.duration && !n.stream.buffer_count);
    asig_stream_start(&n.stream, 2, 0, 0, 0);
    asig_stream_stop(&n.stream);
    CHECK(n.stream.buffer_count_wait == 2);
    asig_stream_increment_wait(&n.stream);
    asig_stream_increment_wait(&n.stream);
    CHECK(n.stream.active && !n.stream.todac);
    asig_stream_start(&n.stream, -1, 0, 0, 0);
    CHECK(n.stream.active);
    asig_stream_init(&n.stream, 0, NULL, NULL, NULL);
    asig_stream_start(&n.stream, 1, 0, 0, 0);
    asig_stream_stop(&n.stream);
    n.stream.data = n.data;
    asig_stream_start(&n.stream, 1, 0, 0, 0);
    asig_stream_stop(&n.stream);
}

/* Track renderer hook order, block count and previous output. */
typedef struct
{
    asig_server *server;
    float *output;
    int block, stage;
    float previous;
} hook_context;

static void before_block(void *context)
{
    hook_context *h = context;
    CHECK(h->stage == 0);
    CHECK(h->server->elapsed_samples == (unsigned long)h->block * 4);
    if (h->block == 0)
        h->server->amp = .25;
    h->stage = 1;
}

static void after_streams(void *context)
{
    hook_context *h = context;
    CHECK(h->stage == 1 && h->output[0] == h->previous);
    CHECK(h->server->elapsed_samples == (unsigned long)h->block * 4);
    h->stage = 2;
}

static void before_output(void *context)
{
    hook_context *h = context;
    CHECK(h->stage == 2);
    CHECK(h->server->elapsed_samples == (unsigned long)(h->block + 1) * 4);
    h->stage = 3;
}

static void test_renderer(void)
{
    asig_server s;
    allocations log = {0};
    asig_allocator a = {&log, test_alloc, test_realloc, test_free};
    const asig_server_hooks hooks = {before_block, after_streams, before_output};
    asig_server_hooks empty_hooks = {0};
    float out[8] = {42};
    hook_context context = {&s, out, 0, 0, 42};
    node n[3];
    sample expected_gain = 0, last = 0, step = 0;
    int b, i, calls, time_count = 0;
    CHECK(asig_server_init(&s, &a) == ASIG_OK);
    CHECK(asig_server_configure(&s, 1000, 4, 2) == ASIG_OK);
    node_init(n, 1);
    node_init(n + 1, 2);
    node_init(n + 2, 4);
    asig_stream_start(&n[1].stream, 0, 2, 0, 1);
    asig_stream_start(&n[2].stream, 2, 0, 1, 1);
    for (i = 0; i < 3; ++i) CHECK(asig_server_add(&s, &n[i].stream) == ASIG_OK);
    calls = log.calls;
    for (b = 0; b < 5; ++b)
    {
        sample target = b == 0 ? 1 : .25;
        context.block = b;
        context.stage = 0;
        asig_server_process(&s, out, &hooks, &context);
        CHECK(context.stage == 3);
        if (target != last)
        {
            time_count = 0;
            step = (target - expected_gain) / 5;
            last = target;
        }

        for (i = 0; i < 4; ++i)
        {
            if (time_count < 5)
            {
                expected_gain += step;
                ++time_count;
            }

            CHECK(out[i * 2] == (float)((float)(b < 2 ? 3 : 1) * expected_gain));
            CHECK(out[i * 2 + 1] == (float)((float)(b < 2 ? 0 : 4) * expected_gain));
        }

        context.previous = out[0];
    }

    CHECK(n[1].calls == 2 && n[2].calls == 3);
    CHECK(n[0].retained == n[0].released && n[0].retained == 5);
    CHECK(log.calls == calls);
    asig_server_clear(&s);
    asig_server_process(&s, out, &empty_hooks, NULL);
    for (i = 0; i < 8; ++i) CHECK(out[i] == 0);
    /* Invalid routing never accesses out of bounds, but processing still runs. */
    CHECK(asig_server_add(&s, &n[0].stream) == ASIG_OK);
    n[0].stream.chnl = -1;
    asig_server_process(&s, out, NULL, NULL);
    CHECK(out[0] == 0);
    n[0].stream.chnl = 2;
    asig_server_process(&s, out, NULL, NULL);
    CHECK(out[0] == 0);
    n[0].stream.chnl = 0;
    n[0].stream.bufsize = 1;
    asig_server_process(&s, out, NULL, NULL);
    CHECK(out[0] == 0);
    n[0].stream.bufsize = 4;
    n[0].stream.data = NULL;
    asig_server_process(&s, out, NULL, NULL);
    CHECK(out[0] == 0);
    n[0].stream.data = n[0].data;
    n[0].stream.process = NULL;
    n[0].stream.retain = n[0].stream.release = NULL;
    asig_server_process(&s, out, NULL, NULL);
    CHECK(out[0] != 0);
    n[0].stream.active = 2;
    asig_server_process(&s, out, NULL, NULL);
    CHECK(out[0] == 0);
    n[0].stream.active = 1;
    n[0].stream.todac = 0;
    asig_server_process(&s, out, NULL, NULL);
    CHECK(out[0] == 0);
    CHECK(log.calls == calls);
    asig_server_destroy(&s);
    CHECK(log.live == 0);
}

static void test_live_mutation(void)
{
    int action;
    for (action = 1; action <= 3; ++action)
    {
        asig_server s;
        float out[4];
        node n[3];
        CHECK(asig_server_init(&s, NULL) == ASIG_OK);
        CHECK(asig_server_configure(&s, 1000, 4, 1) == ASIG_OK);
        CHECK(asig_server_reserve(&s, 1) == ASIG_OK);
        node_init(n, 1);
        node_init(n + 1, 2);
        node_init(n + 2, 3);
        n[0].server = &s;
        n[0].other = action == 2 ? n + 1 : n + 2;
        n[0].action = action;
        CHECK(asig_server_add(&s, &n[0].stream) == ASIG_OK);
        if (action != 2)
            CHECK(asig_server_add(&s, &n[1].stream) == ASIG_OK);
        if (action == 3)
            CHECK(asig_server_add(&s, &n[2].stream) == ASIG_OK);
        asig_server_process(&s, out, NULL, NULL);
        CHECK(n[0].calls == (action == 3 ? 2 : 1));
        CHECK(n[1].calls == (action == 1 ? 0 : 1));
        CHECK(n[2].calls == 0);
        CHECK(n[0].retained == n[0].released);
        asig_server_destroy(&s);
    }
}

static void test_meter(void)
{
    const float output[] = {-2, .5f, 1, -3, NAN, 1};
    float levels[2], previous[] = {2, 1};
    asig_server_peak_squared(output, 3, 2, levels);
    CHECK(levels[0] == 4 && levels[1] == 9);
    asig_server_smooth_meter(levels, previous, 2);
    CHECK(previous[0] == 3 && previous[1] == 5);
    asig_server_peak_squared(NULL, 0, 2, levels);
    CHECK(levels[0] == 0 && levels[1] == 0);
}

static void test_independent_servers(void)
{
    asig_server servers[2], before;
    node nodes[2];
    float output[4];
    int i;
    for (i = 0; i < 2; ++i)
    {
        CHECK(asig_server_init(&servers[i], NULL) == ASIG_OK);
        CHECK(asig_server_configure(&servers[i], 1000 * (i + 1), 4, 1) == ASIG_OK);
        node_init(&nodes[i], (sample)(i + 1));
        nodes[i].stream.sid = asig_server_new_stream_id(&servers[i]);
        CHECK(nodes[i].stream.sid == 1);
        CHECK(asig_server_add(&servers[i], &nodes[i].stream) == ASIG_OK);
    }

    memcpy(&before, &servers[1], sizeof(before));
    asig_server_process(&servers[0], output, NULL, NULL);
    CHECK(nodes[0].calls == 1 && nodes[1].calls == 0);
    CHECK(memcmp(&before, &servers[1], sizeof(before)) == 0);
    memcpy(&before, &servers[0], sizeof(before));
    asig_server_process(&servers[1], output, NULL, NULL);
    CHECK(nodes[1].calls == 1 && output[0] > 0);
    CHECK(memcmp(&before, &servers[0], sizeof(before)) == 0);
    for (i = 0; i < 2; ++i) asig_server_destroy(&servers[i]);
}

static void test_resampling_configuration(void)
{
    asig_server server = {0}, other = {0};
    asig_sine sine = {0};
    asig_chorus chorus = {0};
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_init(&other, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 64, 2) == ASIG_OK);
    CHECK(asig_server_configure(&other, 44100, 128, 1) == ASIG_OK);
    CHECK(asig_server_get_resampling(&server) == 1);
    CHECK(asig_server_get_last_resampling(&server) == 1);
    CHECK(asig_server_begin_resampling(&server, 4) == ASIG_OK);
    CHECK(asig_server_get_sample_rate(&server) == 192000);
    CHECK(asig_server_get_buffer_size(&server) == 256);
    CHECK(asig_sine_init_from_server(&sine, &server, NULL) == ASIG_OK);
    CHECK(asig_chorus_init_from_server(&chorus, &server, &sine.base.stream, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(asig_server_get_sample_rate(&server) == 48000);
    CHECK(asig_server_get_buffer_size(&server) == 64);
    CHECK(asig_server_get_last_resampling(&server) == 4);
    CHECK(sine.base.sr == 192000 && sine.base.bufsize == 256);
    CHECK(chorus.base.sr == 192000 && chorus.base.bufsize == 256);
    asig_sine_process(&sine);
    asig_chorus_process(&chorus);
    asig_chorus_destroy(&chorus);
    asig_sine_destroy(&sine);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, -2) == ASIG_OK);
    CHECK(asig_server_get_last_resampling(&server) == 2);
    CHECK(asig_server_get_sample_rate(&server) == 24000);
    CHECK(asig_server_get_buffer_size(&server) == 32);
    CHECK(asig_sine_init_from_server(&sine, &server, NULL) == ASIG_OK);
    CHECK(sine.base.sr == 24000 && sine.base.bufsize == 32);
    asig_server before = server;
    const int invalid[] = {0, 3, -3, INT_MIN, 1 << 30, -128};
    size_t i;
    for (i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i)
    {
        CHECK(asig_server_begin_resampling(&server, invalid[i]) == ASIG_INVALID_ARGUMENT);
        CHECK(memcmp(&before, &server, sizeof(server)) == 0);
    }

    CHECK(asig_server_configure(&server, 48000, 1, 2) == ASIG_INVALID_ARGUMENT);
    CHECK(memcmp(&before, &server, sizeof(server)) == 0);
    asig_server_end_resampling(&server);
    CHECK(asig_server_get_last_resampling(&server) == -2);
    CHECK(asig_server_get_resampling(&server) == 1);
    CHECK(asig_server_get_sample_rate(&other) == 44100);
    CHECK(asig_server_get_buffer_size(&other) == 128);
    CHECK(asig_server_get_resampling(&other) == 1);
    asig_sine_destroy(&sine);
    CHECK(asig_sine_init_from_server(&sine, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    asig_sine_destroy(&sine);
    CHECK(asig_chorus_init_from_server(&chorus, NULL, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    asig_chorus_destroy(&chorus);
    asig_server_destroy(&other);
    asig_server_destroy(&server);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "server") == 0)
        {
            test_server_lifecycle();

            return 0;
        }

        if (strcmp(argv[1], "stream") == 0)
        {
            test_stream();

            return 0;
        }

        return 1;
    }

    test_stream();
    test_server_lifecycle();
    test_renderer();
    test_resampling_configuration();
    test_live_mutation();
    test_meter();
    test_independent_servers();
    puts("Sine, stream, renderer, allocator and live-registry tests passed.");
    return 0;
}
