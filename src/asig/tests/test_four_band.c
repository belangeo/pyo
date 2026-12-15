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

#include "../src/four_band.h"
#include "../src/output.h"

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

/* Independent allocator failure injection and leak accounting. */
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

static void compare_sample(asig_sample actual, asig_sample expected)
{
    if (isnan(expected))
    {
        assert(isnan(actual));
    }
    else
    {
        assert(actual == expected);
    }
}

static void test_views(void)
{
    asig_sample input[7] = {1, .5, -.5, -1, 0, .2, 0}, mul[7], add[7], raw[4][7];
    asig_stream source, multiplier, offset;
    asig_stream_init(&source, 7, input, NULL, NULL);
    for (int i = 0; i < 7; i++)
    {
        mul[i] = 2;
        add[i] = .25;
    }

    asig_stream_init(&multiplier, 7, mul, NULL, NULL);
    asig_stream_init(&offset, 7, add, NULL, NULL);
    asig_four_band self;
    assert(asig_four_band_init(&self, 48000, 7, &source, NULL) == ASIG_OK);
    asig_four_band_process(&self);
    double history[12];
    memcpy(history, self.x1, sizeof(history));
    for (size_t band = 0; band < 4; band++)
    {
        const asig_stream *output = asig_four_band_get_output(&self, band);
        memcpy(raw[band], output->data, sizeof(raw[band]));
        asig_output first, second;
        assert(asig_output_init(&first, 48000, 7, output, NULL) == ASIG_OK);
        assert(asig_output_init(&second, 48000, 7, output, NULL) == ASIG_OK);
        for (int m = 0; m < 3; m++)
        {
            for (int a = 0; a < 3; a++)
            {
                asig_object_set_mul(&first.base, 2);
                asig_object_set_add(&first.base, .125);
                if (m == 1)
                {
                    asig_object_set_mul_stream(&first.base, &multiplier);
                }
                else if (m == 2)
                {
                    asig_object_set_div_stream(&first.base, &multiplier);
                }

                if (a == 1)
                {
                    asig_object_set_add_stream(&first.base, &offset);
                }
                else if (a == 2)
                {
                    asig_object_set_sub_stream(&first.base, &offset);
                }

                asig_output_process(&first);
                asig_output_process(&second);
                for (int i = 0; i < 7; i++)
                {
                    asig_sample value = m == 2 ? raw[band][i] / 2 : 2 * raw[band][i];
                    asig_sample expected = a == 2 ? value - .25 : value + (a == 1 ? .25 : .125);
                    compare_sample(first.base.data[i], expected);
                    compare_sample(second.base.data[i], raw[band][i]);
                    compare_sample(output->data[i], raw[band][i]);
                }

                assert(memcmp(history, self.x1, sizeof(history)) == 0);
            }
        }

        asig_object_stop(&first.base);
        assert(first.base.data[0] == 0 && output->data[0] == raw[band][0]);
        asig_output_destroy(&first);
        asig_output_destroy(&second);
    }

    asig_four_band_destroy(&self);
}

static void test_failures(void)
{
    asig_sample input[8] = {0};
    asig_stream source;
    asig_stream_init(&source, 8, input, NULL, NULL);
    asig_four_band self = {0};
    assert(asig_four_band_init(NULL, 48000, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_init(&self, 0, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_init(&self, NAN, 8, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_init(&self, 48000, 0, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_init(&self, 48000, -1, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_init(&self, 48000, 9, &source, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_init(&self, 48000, 8, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_init_from_server(&self, NULL, &source, NULL) == ASIG_INVALID_ARGUMENT);
    asig_four_band_destroy(&self);
    for (int fail = 1; fail <= 4; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_four_band_init(&self, 48000, 8, &source, &allocator);
        assert(status == (fail < 4 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_four_band_destroy(&self);
        asig_four_band_destroy(&self);
        assert(log.live == 0);
    }

    asig_allocator bad = {0};
    assert(asig_four_band_init(&self, 48000, 8, &source, &bad) == ASIG_INVALID_ARGUMENT);
    asig_four_band_destroy(&self);
    assert(asig_four_band_init(&self, 48000, 8, &source, NULL) == ASIG_OK);
    assert(asig_four_band_get_output(&self, 4) == NULL);
    assert(asig_four_band_get_output(&self, SIZE_MAX) == NULL);
    assert(asig_four_band_get_output(NULL, 0) == NULL);
    assert(asig_four_band_set_input(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
    asig_stream short_source, empty = {0};
    asig_stream_init(&short_source, 7, input, NULL, NULL);
    assert(asig_four_band_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_input(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq1(NULL, 100) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq1_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq1_stream(&self, &source) == ASIG_OK);
    assert(asig_four_band_set_freq1_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq1_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(self.freq1_stream == &source);
    assert(asig_four_band_set_freq2(NULL, 100) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq2_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq2_stream(&self, &source) == ASIG_OK);
    assert(asig_four_band_set_freq2_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq2_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(self.freq2_stream == &source);
    assert(asig_four_band_set_freq3(NULL, 100) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq3_stream(NULL, &source) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq3_stream(&self, &source) == ASIG_OK);
    assert(asig_four_band_set_freq3_stream(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_four_band_set_freq3_stream(&self, &empty) == ASIG_INVALID_ARGUMENT);
    assert(self.freq3_stream == &source);
    void (*kernel)(asig_four_band *) = self.kernel;
    for (size_t band = 0; band < 4; band++)
    {
        const asig_stream *output = asig_four_band_get_output(&self, band);
        assert(asig_four_band_set_input(&self, output) == ASIG_INVALID_ARGUMENT);
        assert(asig_four_band_set_freq1_stream(&self, output) == ASIG_INVALID_ARGUMENT);
        assert(asig_four_band_set_freq2_stream(&self, output) == ASIG_INVALID_ARGUMENT);
        assert(asig_four_band_set_freq3_stream(&self, output) == ASIG_INVALID_ARGUMENT);
        assert(self.kernel == kernel && self.input == &source);
    }

    assert(asig_four_band_set_freq1(&self, 123.00000000000003) == ASIG_OK);
    assert(asig_four_band_set_freq1_stream(&self, &source) == ASIG_OK);
    assert(asig_four_band_set_freq1_stream(&self, NULL) == ASIG_OK);
    assert(self.freq1 == 123.00000000000003 && self.freq1_stream == NULL);
    assert(asig_four_band_set_freq2(&self, 123.00000000000003) == ASIG_OK);
    assert(asig_four_band_set_freq2_stream(&self, &source) == ASIG_OK);
    assert(asig_four_band_set_freq2_stream(&self, NULL) == ASIG_OK);
    assert(self.freq2 == 123.00000000000003 && self.freq2_stream == NULL);
    assert(asig_four_band_set_freq3(&self, 123.00000000000003) == ASIG_OK);
    assert(asig_four_band_set_freq3_stream(&self, &source) == ASIG_OK);
    assert(asig_four_band_set_freq3_stream(&self, NULL) == ASIG_OK);
    assert(self.freq3 == 123.00000000000003 && self.freq3_stream == NULL);
    asig_four_band_destroy(&self);
    asig_four_band_destroy(NULL);
}

static void test_server_configuration(void)
{
    asig_server server;
    asig_sample input[16] = {0};
    asig_stream source;
    asig_stream_init(&source, 16, input, NULL, NULL);
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_four_band self;
    assert(asig_four_band_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(self.base.sr == 96000 && self.base.bufsize == 16);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    assert(server.stream_count == 1);
    asig_four_band_destroy(&self);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{

    test_views();
    test_failures();

    test_server_configuration();
    puts("FourBand native tests passed.");

    return 0;
}
