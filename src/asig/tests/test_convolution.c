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

static void test_convolve_validation(void)
{
    asig_sample input[17] = {0}, taps[4] = {1, .5, .25, 1};
    asig_table table;
    asig_table_init(&table, taps, 3, 8000);
    asig_stream source, short_source;
    asig_stream_init(&source, 17, input, NULL, NULL);
    asig_stream_init(&short_source, 1, input, NULL, NULL);
    int order = 15, kind = 0;
    (void)order;
    (void)kind;
    asig_convolve self = {0};
    for (int fail = 1; fail <= 3; ++fail)
    {
        allocations log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_convolve_init(&self, 8000, 17, &source, &table, 16, &allocator);
        CHECK(status == (fail <= 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_convolve_destroy(&self);
        asig_convolve_destroy(&self);
        CHECK(log.live == 0);
    }

    CHECK(asig_convolve_init(&self, 8000, 17, &source, &table, 16, NULL) == ASIG_OK);
    CHECK(asig_convolve_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_convolve_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_convolve_set_table(&self, NULL) == ASIG_INVALID_ARGUMENT);
    CHECK(self.table == &table);
    asig_convolve_destroy(&self);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 8000, 8, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_convolve_init_from_server(&self, &server, &source, &table, 16, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(self.base.sr == 16000 && self.base.bufsize == 16);
    CHECK(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_object_play(&self.base);
    self.base.stream.process(self.base.stream.object);
    asig_object_stop(&self.base);
    CHECK(self.base.data[0] == 0);
    asig_convolve_destroy(&self);
    CHECK(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_ir_win_sinc_validation(void)
{
    asig_sample input[17] = {0}, taps[4] = {1, .5, .25, 1};
    asig_table table;
    asig_table_init(&table, taps, 3, 8000);
    asig_stream source, short_source;
    asig_stream_init(&source, 17, input, NULL, NULL);
    asig_stream_init(&short_source, 1, input, NULL, NULL);
    int order = 15, kind = 0;
    (void)order;
    (void)kind;
    asig_ir_win_sinc self = {0};
    for (int fail = 1; fail <= 5; ++fail)
    {
        allocations log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_ir_win_sinc_init(&self, 8000, 17, &source, order, kind, &allocator);
        CHECK(status == (fail <= 4 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_ir_win_sinc_destroy(&self);
        asig_ir_win_sinc_destroy(&self);
        CHECK(log.live == 0);
    }

    CHECK(asig_ir_win_sinc_init(&self, 8000, 17, &source, order, kind, NULL) == ASIG_OK);
    CHECK(asig_ir_win_sinc_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_win_sinc_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_win_sinc_set_freq_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_win_sinc_set_bandwidth_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    asig_ir_win_sinc_destroy(&self);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 8000, 8, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_ir_win_sinc_init_from_server(&self, &server, &source, order, kind, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(self.base.sr == 16000 && self.base.bufsize == 16);
    CHECK(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_object_play(&self.base);
    self.base.stream.process(self.base.stream.object);
    asig_object_stop(&self.base);
    CHECK(self.base.data[0] == 0);
    asig_ir_win_sinc_destroy(&self);
    CHECK(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_ir_average_validation(void)
{
    asig_sample input[17] = {0}, taps[4] = {1, .5, .25, 1};
    asig_table table;
    asig_table_init(&table, taps, 3, 8000);
    asig_stream source, short_source;
    asig_stream_init(&source, 17, input, NULL, NULL);
    asig_stream_init(&short_source, 1, input, NULL, NULL);
    int order = 15, kind = 0;
    (void)order;
    (void)kind;
    asig_ir_average self = {0};
    for (int fail = 1; fail <= 4; ++fail)
    {
        allocations log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_ir_average_init(&self, 8000, 17, &source, order, &allocator);
        CHECK(status == (fail <= 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_ir_average_destroy(&self);
        asig_ir_average_destroy(&self);
        CHECK(log.live == 0);
    }

    CHECK(asig_ir_average_init(&self, 8000, 17, &source, order, NULL) == ASIG_OK);
    CHECK(asig_ir_average_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_average_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    asig_ir_average_destroy(&self);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 8000, 8, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_ir_average_init_from_server(&self, &server, &source, order, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(self.base.sr == 16000 && self.base.bufsize == 16);
    CHECK(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_object_play(&self.base);
    self.base.stream.process(self.base.stream.object);
    asig_object_stop(&self.base);
    CHECK(self.base.data[0] == 0);
    asig_ir_average_destroy(&self);
    CHECK(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_ir_pulse_validation(void)
{
    asig_sample input[17] = {0}, taps[4] = {1, .5, .25, 1};
    asig_table table;
    asig_table_init(&table, taps, 3, 8000);
    asig_stream source, short_source;
    asig_stream_init(&source, 17, input, NULL, NULL);
    asig_stream_init(&short_source, 1, input, NULL, NULL);
    int order = 15, kind = 0;
    (void)order;
    (void)kind;
    asig_ir_pulse self = {0};
    for (int fail = 1; fail <= 4; ++fail)
    {
        allocations log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_ir_pulse_init(&self, 8000, 17, &source, order, kind, &allocator);
        CHECK(status == (fail <= 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_ir_pulse_destroy(&self);
        asig_ir_pulse_destroy(&self);
        CHECK(log.live == 0);
    }

    CHECK(asig_ir_pulse_init(&self, 8000, 17, &source, order, kind, NULL) == ASIG_OK);
    CHECK(asig_ir_pulse_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_pulse_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_pulse_set_freq_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_pulse_set_bandwidth_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    asig_ir_pulse_destroy(&self);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 8000, 8, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_ir_pulse_init_from_server(&self, &server, &source, order, kind, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(self.base.sr == 16000 && self.base.bufsize == 16);
    CHECK(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_object_play(&self.base);
    self.base.stream.process(self.base.stream.object);
    asig_object_stop(&self.base);
    CHECK(self.base.data[0] == 0);
    asig_ir_pulse_destroy(&self);
    CHECK(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_ir_fm_validation(void)
{
    asig_sample input[17] = {0}, taps[4] = {1, .5, .25, 1};
    asig_table table;
    asig_table_init(&table, taps, 3, 8000);
    asig_stream source, short_source;
    asig_stream_init(&source, 17, input, NULL, NULL);
    asig_stream_init(&short_source, 1, input, NULL, NULL);
    int order = 15, kind = 0;
    (void)order;
    (void)kind;
    asig_ir_fm self = {0};
    for (int fail = 1; fail <= 4; ++fail)
    {
        allocations log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_ir_fm_init(&self, 8000, 17, &source, order, &allocator);
        CHECK(status == (fail <= 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_ir_fm_destroy(&self);
        asig_ir_fm_destroy(&self);
        CHECK(log.live == 0);
    }

    CHECK(asig_ir_fm_init(&self, 8000, 17, &source, order, NULL) == ASIG_OK);
    CHECK(asig_ir_fm_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_fm_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_fm_set_carrier_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_fm_set_ratio_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    CHECK(asig_ir_fm_set_index_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    asig_ir_fm_destroy(&self);
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 8000, 8, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    CHECK(asig_ir_fm_init_from_server(&self, &server, &source, order, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    CHECK(self.base.sr == 16000 && self.base.bufsize == 16);
    CHECK(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_object_play(&self.base);
    self.base.stream.process(self.base.stream.object);
    asig_object_stop(&self.base);
    CHECK(self.base.data[0] == 0);
    asig_ir_fm_destroy(&self);
    CHECK(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_delay_and_pulse_limits(void)
{
    asig_sample samples[] = {1, 2, 3, 4};
    asig_sample taps[] = {1, 1};
    asig_table table;
    asig_table_init(&table, taps, 1, 8000);
    asig_stream source;
    asig_stream_init(&source, 4, samples, NULL, NULL);
    asig_convolve convolution;
    CHECK(asig_convolve_init(&convolution, 8000, 4, &source, &table, 3, NULL) == ASIG_OK);
    asig_convolve_process(&convolution);
    CHECK(convolution.base.data[0] == 0);
    CHECK(convolution.base.data[1] == 1);
    CHECK(convolution.base.data[2] == 2);
    CHECK(convolution.base.data[3] == 3);
    asig_convolve_destroy(&convolution);
    CHECK(asig_convolve_init(&convolution, 8000, 4, &source, &table, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_ir_pulse pulse;
    CHECK(asig_ir_pulse_init(&pulse, 8000, 4, &source, 16, 0, NULL) == ASIG_OK);
    CHECK(asig_ir_pulse_set_freq(&pulse, NAN) == ASIG_INVALID_ARGUMENT);
    asig_sample frequencies[] = {NAN, 1000, 1000, 1000};
    asig_stream control;
    asig_stream_init(&control, 4, frequencies, NULL, NULL);
    CHECK(asig_ir_pulse_set_freq_stream(&pulse, &control) == ASIG_OK);
    asig_ir_pulse_process(&pulse);
    CHECK(pulse.count == 0 && pulse.last_freq == -1);
    for (int i = 0; i < 4; ++i)
    {
        CHECK(pulse.base.data[i] == 0);
    }

    frequencies[0] = 1000;
    asig_ir_pulse_process(&pulse);
    CHECK(pulse.count == 4 && pulse.last_freq == 1000);
    asig_ir_pulse_destroy(&pulse);
}

int main(void)
{
    test_delay_and_pulse_limits();

    test_convolve_validation();

    test_ir_win_sinc_validation();

    test_ir_average_validation();

    test_ir_pulse_validation();

    test_ir_fm_validation();

    return 0;
}
