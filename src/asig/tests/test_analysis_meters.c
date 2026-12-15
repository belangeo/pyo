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

#include "z_cross.h"
#include "peak_amp.h"
#include "rms.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Report failed assertions even in release builds. */
#define CHECK(condition) \
    do \
    { \
        if (!(condition)) \
        { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

/* Allocation accounting with an optional injected failure. */
typedef struct
{
    int live;
    int fail;
} allocation_log;

static void *allocate(void *context, size_t size)
{
    allocation_log *log = context;
    if (log->fail)
    {
        return NULL;
    }

    void *pointer = malloc(size);
    if (pointer)
    {
        ++log->live;
    }

    return pointer;
}

static void *resize(void *context, void *pointer, size_t size)
{
    allocation_log *log = context;
    if (log->fail)
    {
        return NULL;
    }

    return realloc(pointer, size);
}

static void release(void *context, void *pointer)
{
    allocation_log *log = context;
    --log->live;
    free(pointer);
}

static void check_close(asig_sample actual, double expected)
{
    CHECK(fabs(actual - expected) < 2e-6);
}

static void test_measurements(void)
{
    asig_sample input_data[] = {0, -1, 1, -.1, .1, -.5, .25};
    asig_stream input;
    asig_stream_init(&input, 7, input_data, NULL, NULL);
    asig_z_cross crossings;
    asig_peak_amp peak;
    asig_rms rms;
    CHECK(asig_z_cross_init(&crossings, 48000, 7, &input, NULL) == ASIG_OK);
    CHECK(asig_peak_amp_init(&peak, 48000, 7, &input, NULL) == ASIG_OK);
    CHECK(asig_rms_init(&rms, 48000, 7, &input, NULL) == ASIG_OK);
    asig_z_cross_process(&crossings);
    asig_peak_amp_process(&peak);
    asig_rms_process(&rms);
    for (int i = 0; i < 7; ++i)
    {
        CHECK(crossings.base.data[i] == 0);
        CHECK(peak.base.data[i] == 0);
        CHECK(rms.base.data[i] == 0);
    }

    check_close(asig_peak_amp_get_value(&peak), 1);
    check_close(asig_rms_get_value(&rms), sqrt(2.3325 / 7));
    asig_z_cross_set_thresh(&crossings, .3);
    asig_z_cross_process(&crossings);
    asig_peak_amp_process(&peak);
    asig_rms_process(&rms);
    for (int i = 0; i < 7; ++i)
    {
        check_close(crossings.base.data[i], 6.0 / 7);
        CHECK(peak.base.data[i] == 1);
        check_close(rms.base.data[i], sqrt(2.3325 / 7));
    }

    asig_z_cross_process(&crossings);
    check_close(crossings.base.data[0], 5.0 / 7);
    asig_z_cross_destroy(&crossings);
    asig_peak_amp_destroy(&peak);
    asig_rms_destroy(&rms);
}

static void test_arithmetic_and_history(void)
{
    asig_sample input_data[] = {-1, 1, -1, 1};
    asig_sample multiplier[] = {2, -2, .5, 4};
    asig_sample offset[] = {.1, -.2, .3, -.4};
    asig_stream input, mul, add;
    asig_stream_init(&input, 4, input_data, NULL, NULL);
    asig_stream_init(&mul, 4, multiplier, NULL, NULL);
    asig_stream_init(&add, 4, offset, NULL, NULL);
    {
        asig_z_cross self;
        CHECK(asig_z_cross_init(&self, 48000, 4, &input, NULL) == ASIG_OK);
        asig_z_cross_process(&self);
        for (int mul_mode = 0; mul_mode < 3; ++mul_mode)
        {
            for (int add_mode = 0; add_mode < 3; ++add_mode)
            {
                asig_object_set_mul(&self.base, 2);
                if (mul_mode == 1)
                {
                    asig_object_set_mul_stream(&self.base, &mul);
                }
                else if (mul_mode == 2)
                {
                    asig_object_set_div_stream(&self.base, &mul);
                }

                asig_object_set_add(&self.base, .25);
                if (add_mode == 1)
                {
                    asig_object_set_add_stream(&self.base, &add);
                }
                else if (add_mode == 2)
                {
                    asig_object_set_sub_stream(&self.base, &add);
                }

                asig_z_cross_process(&self);
                for (int i = 0; i < 4; ++i)
                {
                    double value = mul_mode == 0 ? 2 : mul_mode == 1 ? multiplier[i] : 1.0 / multiplier[i];
                    value += add_mode == 0 ? .25 : add_mode == 1 ? offset[i] : -offset[i];
                    check_close(self.base.data[i], value);
                }
            }
        }

        asig_object_stop(&self.base);
        for (int i = 0; i < 4; ++i)
        {
            CHECK(self.base.data[i] == 0);
        }

        asig_object_play(&self.base);
        CHECK(self.base.stream.active);
        asig_z_cross_destroy(&self);
        asig_z_cross_destroy(&self);
    }

    {
        asig_peak_amp self;
        CHECK(asig_peak_amp_init(&self, 48000, 4, &input, NULL) == ASIG_OK);
        asig_peak_amp_process(&self);
        for (int mul_mode = 0; mul_mode < 3; ++mul_mode)
        {
            for (int add_mode = 0; add_mode < 3; ++add_mode)
            {
                asig_object_set_mul(&self.base, 2);
                if (mul_mode == 1)
                {
                    asig_object_set_mul_stream(&self.base, &mul);
                }
                else if (mul_mode == 2)
                {
                    asig_object_set_div_stream(&self.base, &mul);
                }

                asig_object_set_add(&self.base, .25);
                if (add_mode == 1)
                {
                    asig_object_set_add_stream(&self.base, &add);
                }
                else if (add_mode == 2)
                {
                    asig_object_set_sub_stream(&self.base, &add);
                }

                asig_peak_amp_process(&self);
                for (int i = 0; i < 4; ++i)
                {
                    double value = mul_mode == 0 ? 2 : mul_mode == 1 ? multiplier[i] : 1.0 / multiplier[i];
                    value += add_mode == 0 ? .25 : add_mode == 1 ? offset[i] : -offset[i];
                    check_close(self.base.data[i], value);
                }
            }
        }

        asig_object_stop(&self.base);
        for (int i = 0; i < 4; ++i)
        {
            CHECK(self.base.data[i] == 0);
        }

        asig_object_play(&self.base);
        CHECK(self.base.stream.active);
        asig_peak_amp_destroy(&self);
        asig_peak_amp_destroy(&self);
    }

    {
        asig_rms self;
        CHECK(asig_rms_init(&self, 48000, 4, &input, NULL) == ASIG_OK);
        asig_rms_process(&self);
        for (int mul_mode = 0; mul_mode < 3; ++mul_mode)
        {
            for (int add_mode = 0; add_mode < 3; ++add_mode)
            {
                asig_object_set_mul(&self.base, 2);
                if (mul_mode == 1)
                {
                    asig_object_set_mul_stream(&self.base, &mul);
                }
                else if (mul_mode == 2)
                {
                    asig_object_set_div_stream(&self.base, &mul);
                }

                asig_object_set_add(&self.base, .25);
                if (add_mode == 1)
                {
                    asig_object_set_add_stream(&self.base, &add);
                }
                else if (add_mode == 2)
                {
                    asig_object_set_sub_stream(&self.base, &add);
                }

                asig_rms_process(&self);
                for (int i = 0; i < 4; ++i)
                {
                    double value = mul_mode == 0 ? 2 : mul_mode == 1 ? multiplier[i] : 1.0 / multiplier[i];
                    value += add_mode == 0 ? .25 : add_mode == 1 ? offset[i] : -offset[i];
                    check_close(self.base.data[i], value);
                }
            }
        }

        asig_object_stop(&self.base);
        for (int i = 0; i < 4; ++i)
        {
            CHECK(self.base.data[i] == 0);
        }

        asig_object_play(&self.base);
        CHECK(self.base.stream.active);
        asig_rms_destroy(&self);
        asig_rms_destroy(&self);
    }

}

static void test_configuration(void)
{
    asig_sample data[] = {0, 1, 0, -1};
    asig_stream input, short_input;
    asig_stream_init(&input, 4, data, NULL, NULL);
    asig_stream_init(&short_input, 1, data, NULL, NULL);
    allocation_log log = {0};
    asig_allocator allocator = {&log, allocate, resize, release};
    {
        asig_z_cross self = {0};
        CHECK(asig_z_cross_init(NULL, 48000, 4, &input, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_z_cross_init(&self, 48000, 0, &input, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_z_cross_init(&self, NAN, 4, &input, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_z_cross_init(&self, 48000, 4, &short_input, NULL) == ASIG_INVALID_ARGUMENT);
        log.fail = 1;
        CHECK(asig_z_cross_init(&self, 48000, 4, &input, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_z_cross_destroy(&self);
        CHECK(log.live == 0);
        log.fail = 0;
        CHECK(asig_z_cross_init(&self, 48000, 4, &input, &allocator) == ASIG_OK);
        CHECK(log.live == 1);
        CHECK(asig_z_cross_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_z_cross_set_input(&self, &short_input) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_z_cross_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
        CHECK(self.input == &input);
        CHECK(asig_z_cross_get_stream(&self) == &self.base.stream);
        CHECK(asig_z_cross_get_data(&self) == self.base.data);
        asig_z_cross_destroy(&self);
        CHECK(log.live == 0);
    }

    {
        asig_peak_amp self = {0};
        CHECK(asig_peak_amp_init(NULL, 48000, 4, &input, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_peak_amp_init(&self, 48000, 0, &input, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_peak_amp_init(&self, NAN, 4, &input, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_peak_amp_init(&self, 48000, 4, &short_input, NULL) == ASIG_INVALID_ARGUMENT);
        log.fail = 1;
        CHECK(asig_peak_amp_init(&self, 48000, 4, &input, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_peak_amp_destroy(&self);
        CHECK(log.live == 0);
        log.fail = 0;
        CHECK(asig_peak_amp_init(&self, 48000, 4, &input, &allocator) == ASIG_OK);
        CHECK(log.live == 1);
        CHECK(asig_peak_amp_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_peak_amp_set_input(&self, &short_input) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_peak_amp_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
        CHECK(self.input == &input);
        CHECK(asig_peak_amp_get_stream(&self) == &self.base.stream);
        CHECK(asig_peak_amp_get_data(&self) == self.base.data);
        asig_peak_amp_destroy(&self);
        CHECK(log.live == 0);
    }

    {
        asig_rms self = {0};
        CHECK(asig_rms_init(NULL, 48000, 4, &input, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_rms_init(&self, 48000, 0, &input, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_rms_init(&self, NAN, 4, &input, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_rms_init(&self, 48000, 4, &short_input, NULL) == ASIG_INVALID_ARGUMENT);
        log.fail = 1;
        CHECK(asig_rms_init(&self, 48000, 4, &input, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_rms_destroy(&self);
        CHECK(log.live == 0);
        log.fail = 0;
        CHECK(asig_rms_init(&self, 48000, 4, &input, &allocator) == ASIG_OK);
        CHECK(log.live == 1);
        CHECK(asig_rms_set_input(&self, NULL) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_rms_set_input(&self, &short_input) == ASIG_INVALID_ARGUMENT);
        CHECK(asig_rms_set_input(&self, &self.base.stream) == ASIG_INVALID_ARGUMENT);
        CHECK(self.input == &input);
        CHECK(asig_rms_get_stream(&self) == &self.base.stream);
        CHECK(asig_rms_get_data(&self) == self.base.data);
        asig_rms_destroy(&self);
        CHECK(log.live == 0);
    }

}

static void test_server_configuration(void)
{
    asig_server server;
    CHECK(asig_server_init(&server, NULL) == ASIG_OK);
    CHECK(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    CHECK(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    asig_sample data[8] = {0};
    asig_stream input;
    asig_stream_init(&input, 8, data, NULL, NULL);
    asig_z_cross crossings;
    asig_peak_amp peak;
    asig_rms rms;
    CHECK(asig_z_cross_init_from_server(&crossings, &server, &input, NULL) == ASIG_OK);
    CHECK(asig_peak_amp_init_from_server(&peak, &server, &input, NULL) == ASIG_OK);
    CHECK(asig_rms_init_from_server(&rms, &server, &input, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    asig_object *objects[] = {&crossings.base, &peak.base, &rms.base};
    for (int i = 0; i < 3; ++i)
    {
        CHECK(objects[i]->sr == 96000 && objects[i]->bufsize == 8);
        CHECK(asig_server_add(&server, &objects[i]->stream) == ASIG_OK);
        CHECK(objects[i]->stream.server == &server);
    }

    asig_z_cross_destroy(&crossings);
    asig_server_destroy(&server);
    CHECK(peak.base.stream.server == NULL);
    CHECK(rms.base.stream.server == NULL);
    asig_peak_amp_destroy(&peak);
    asig_rms_destroy(&rms);
}

int main(void)
{
    test_measurements();
    test_arithmetic_and_history();
    test_configuration();
    test_server_configuration();

    return 0;
}
