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

#include "../src/waveguide.h"

/* Keep assertions enabled in release-configured builds. */
#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Independent allocator failure injection and live-allocation counting. */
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
    asig_waveguide self = {0};
    assert(asig_waveguide_init(NULL, 48000, 8, &source, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_init(&self, 0, 8, &source, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_init(&self, NAN, 8, &source, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_init(&self, 48000, 0, &source, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_init(&self, 48000, -1, &source, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_init(&self, 48000, 9, &source, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_init(&self, 48000, 8, NULL, 20, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_init_from_server(&self, NULL, &source, 20, NULL) == ASIG_INVALID_ARGUMENT);
    /* Reject only unsafe ring dimensions and nonfinite/zero minimum frequencies. */
    const double invalid_minima[] = {0, -1, NAN, INFINITY, 1e-300, 1e300, 1000000};
    for (size_t i = 0; i < sizeof(invalid_minima) / sizeof(invalid_minima[0]); i++)
    {
        assert(asig_waveguide_init(&self, 48000, 8, &source, invalid_minima[i], NULL) == ASIG_INVALID_ARGUMENT);
        asig_waveguide_destroy(&self);
    }

    for (int fail = 1; fail <= 3; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_waveguide_init(&self, 48000, 8, &source, 20, &allocator);
        assert(status == (fail < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_waveguide_destroy(&self);
        asig_waveguide_destroy(&self);
        assert(!log.live);
    }

    asig_allocator bad = {0};
    assert(asig_waveguide_init(&self, 48000, 8, &source, 20, &bad) == ASIG_INVALID_ARGUMENT);
    asig_waveguide_destroy(&self);
    assert(asig_waveguide_init(&self, 48000, 8, &source, 20, NULL) == ASIG_OK);
    assert(asig_waveguide_set_input(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_input(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(self.input == &source);
    assert(asig_waveguide_set_freq(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_dur(NULL, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_freq_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_dur_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_freq_stream(&self, &source) == ASIG_OK);
    assert(asig_waveguide_set_dur_stream(&self, &source) == ASIG_OK);
    void (*kernel)(asig_waveguide *) = self.kernel;
    assert(asig_waveguide_set_freq_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_dur_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_freq_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_dur_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_freq_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_dur_stream(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(asig_waveguide_set_freq(&self, NAN) == ASIG_INVALID_ARGUMENT);
    assert(self.freq_stream == &source && self.dur_stream == &source && self.kernel == kernel);
    assert(asig_waveguide_set_freq(&self, INFINITY) == ASIG_OK);
    assert(asig_waveguide_set_dur(&self, .3) == ASIG_OK);
    asig_waveguide_process(&self);
    assert(self.last_freq == self.nyquist);
    assert(asig_waveguide_set_freq(&self, -INFINITY) == ASIG_OK);
    asig_waveguide_process(&self);
    assert(self.last_freq == self.min_freq);
    assert(asig_waveguide_set_freq(&self, 100.00000000000003) == ASIG_OK);
    assert(asig_waveguide_set_dur(&self, .9900000000000001) == ASIG_OK);
    assert(asig_waveguide_set_freq_stream(&self, &source) == ASIG_OK);
    assert(asig_waveguide_set_dur_stream(&self, &source) == ASIG_OK);
    assert(asig_waveguide_set_freq_stream(&self, NULL) == ASIG_OK);
    assert(asig_waveguide_set_dur_stream(&self, NULL) == ASIG_OK);
    assert(self.freq == 100.00000000000003 && self.dur == .9900000000000001);
    asig_waveguide_destroy(&self);
    asig_waveguide_reset(NULL);
    asig_waveguide_destroy(NULL);
    /* A minimum above the upper frequency clamp remains valid when original indices are safe. */
    assert(asig_waveguide_init(&self, 48000, 8, &source, 80000, NULL) == ASIG_OK);
    assert(self.size == 1);
    asig_waveguide_process(&self);
    asig_waveguide_destroy(&self);
}

static void test_nan_frequency_hold(void)
{
    asig_sample input[4] = {1, 1, 1, 1}, frequency[4] = {NAN, NAN, NAN, NAN};
    asig_stream source, control;
    asig_stream_init(&source, 4, input, NULL, NULL);
    asig_stream_init(&control, 4, frequency, NULL, NULL);
    asig_waveguide self;
    assert(asig_waveguide_init(&self, 48000, 4, &source, 20, NULL) == ASIG_OK);
    assert(asig_waveguide_set_freq_stream(&self, &control) == ASIG_OK);
    asig_waveguide_process(&self);
    assert(self.in_count == 0 && self.last_freq == -1 && self.last_samp_del == -1);
    for (int i = 0; i < 4; i++)
    {
        assert(self.base.data[i] == 0);
        frequency[i] = 440;
    }

    asig_waveguide_process(&self);
    assert(self.in_count == 4 && self.last_freq == (asig_sample)440);
    assert(asig_waveguide_set_dur_stream(&self, &control) == ASIG_OK);
    for (int i = 0; i < 4; i++)
    {
        frequency[i] = NAN;
    }

    asig_waveguide_process(&self);
    assert(self.in_count == 4 && self.last_freq == (asig_sample)440);
    asig_waveguide_destroy(&self);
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
    asig_waveguide self;
    assert(asig_waveguide_init_from_server(&self, &server, &source, 20, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 16 && self.size == 4800);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(server.stream_count == 1);
    asig_object_play(&self.base);
    assert(self.base.stream.active);
    asig_waveguide_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{

    test_invalid_and_failures();
    test_nan_frequency_hold();
    test_configuration_snapshot();
    puts("Waveguide native tests passed.");

    return 0;
}
