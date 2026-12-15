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

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Allocation-failure injection with live-allocation and callback counters. */
typedef struct
{
    int remaining;
    int live;
    int calls;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *data = malloc(bytes);
    if (data)
    {
        state->live++;
    }

    return data;
}

static void *resize(void *context, void *data, size_t bytes)
{
    (void)context;
    return realloc(data, bytes);
}

static void release(void *context, void *data)
{
    allocation_state *state = context;
    if (data)
    {
        state->live--;
        free(data);
    }
}

static void near(double actual, double expected)
{
#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual - expected) < 2e-12 * (1 + fabs(expected)));
#else
    assert(fabs(actual - expected) < 2e-5 * (1 + fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

static void test_kernel(void)
{
    assert(!asig_fft_size_is_valid(0));
    assert(!asig_fft_size_is_valid(-2));
    assert(!asig_fft_size_is_valid(1));
    assert(!asig_fft_size_is_valid(12));
    assert(!asig_fft_size_is_valid(INT_MAX));
    assert(asig_fft_forward(NULL, NULL, 16, NULL) == ASIG_INVALID_ARGUMENT);
    for (int n = 2; n <= 128; n *= 2)
    {
        asig_sample input[128], work[128], packed[128], result[128], factors[4][16];
        asig_sample *twiddle[4] = {factors[0], factors[1], factors[2], factors[3]};
        assert(asig_fft_compute_twiddle(twiddle, n) == ASIG_OK);
        for (int i = 0; i < n; i++)
        {
            input[i] = work[i] = (asig_sample)(sin(.71 * i) + .2 * cos(.27 * i));
        }

        assert(asig_fft_forward(work, packed, n, twiddle) == ASIG_OK);
        /* An independent DFT verifies packing, signs, and forward normalization. */
        for (int k = 0; k <= n / 2; k++)
        {
            double real = 0, imag = 0;
            for (int i = 0; i < n; i++)
            {
                double phase = 2 * 3.14159265358979323846 * k * i / n;
                real += input[i] * cos(phase) / n;
                imag -= input[i] * sin(phase) / n;
            }

            near(packed[k], real);
            if (k > 0 && k < n / 2)
            {
                near(packed[n - k], imag);
            }
        }

        assert(asig_fft_inverse(packed, result, n, twiddle) == ASIG_OK);
        for (int i = 0; i < n; i++)
        {
            near(result[i], input[i]);
        }
    }
}

static void test_pair_and_views(void)
{
    asig_sample real[4] = {3, -3, -3, 3}, imag[4] = {4, 4, -4, -4};
    asig_stream rs, is;
    asig_stream_init(&rs, 4, real, NULL, NULL);
    asig_stream_init(&is, 4, imag, NULL, NULL);
    asig_car_to_pol polar;
    asig_pol_to_car cartesian;
    asig_output magnitude, angle;
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    assert(asig_car_to_pol_init_from_server(&polar, &server, &rs, &is, NULL) == ASIG_OK);
    const asig_stream *mag = asig_car_to_pol_get_output(&polar, ASIG_CAR_TO_POL_MAG);
    const asig_stream *ang = asig_car_to_pol_get_output(&polar, ASIG_CAR_TO_POL_ANGLE);
    assert(!asig_car_to_pol_get_output(&polar, (asig_car_to_pol_output)-1));
    assert(!asig_car_to_pol_get_output(&polar, (asig_car_to_pol_output)2));
    assert(asig_pol_to_car_init_from_server(&cartesian, &server, mag, ang, NULL) == ASIG_OK);
    assert(asig_output_init(&magnitude, 48000, 4, mag, NULL) == ASIG_OK);
    assert(asig_output_init(&angle, 48000, 4, ang, NULL) == ASIG_OK);
    asig_object_set_mul(&magnitude.base, 2);
    assert(asig_server_add(&server, &polar.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &magnitude.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &angle.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &cartesian.base.stream) == ASIG_OK);
    assert(server.stream_count == 4 && !mag->server && !ang->server);
    asig_stream_start(&polar.base.stream, 0, 0, 0, 0);
    asig_stream_start(&cartesian.base.stream, 0, 0, 0, 0);
    asig_object_play(&magnitude.base);
    asig_object_play(&angle.base);
    float output[4];
    asig_server_process(&server, output, NULL, NULL);
    for (int i = 0; i < 4; i++)
    {
        near(mag->data[i], 5);
        near(magnitude.base.data[i], 10);
        near(angle.base.data[i], atan2(imag[i], real[i]));
        near(cartesian.base.outputs[0].data[i], real[i]);
        near(cartesian.base.outputs[1].data[i], imag[i]);
    }

    asig_object_stop(&magnitude.base);
    real[0] = 0;
    imag[0] = 2;
    asig_server_process(&server, output, NULL, NULL);
    near(mag->data[0], 2);
    near(magnitude.base.data[0], 0);
    near(angle.base.data[0], 3.14159265358979323846 / 2);
    assert(asig_car_to_pol_set_inputs(&polar, &is, NULL) == ASIG_INVALID_ARGUMENT);
    assert(polar.real == &rs && polar.imag == &is);
    assert(asig_output_set_source(&angle, NULL) == ASIG_INVALID_ARGUMENT && angle.source == ang);
    asig_output_destroy(&angle);
    asig_output_destroy(&magnitude);
    asig_pol_to_car_destroy(&cartesian);
    asig_car_to_pol_destroy(&polar);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

/* A producer callback makes repeated processing visible to the scheduler test. */
static void counted_process(void *object)
{
    asig_multi_output *self = object;
    self->samples[0]++;
    self->samples[self->bufsize] = self->samples[0];
}

static void test_single_processing(void)
{
    asig_server server;
    asig_multi_output producer;
    asig_output a, b;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    assert(asig_multi_output_init(&producer, 48000, 4, 2, NULL, counted_process, &producer) == ASIG_OK);
    assert(asig_output_init(&a, 48000, 4, &producer.outputs[0], NULL) == ASIG_OK);
    assert(asig_output_init(&b, 48000, 4, &producer.outputs[1], NULL) == ASIG_OK);
    assert(asig_server_add(&server, &producer.stream) == ASIG_OK);
    assert(asig_server_add(&server, &a.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &b.base.stream) == ASIG_OK);
    asig_stream_start(&producer.stream, 0, 0, 0, 0);
    asig_object_play(&a.base);
    asig_object_play(&b.base);
    float output[4];
    for (int i = 1; i <= 5; i++)
    {
        asig_server_process(&server, output, NULL, NULL);
        assert(a.base.data[0] == i && b.base.data[0] == i);
    }

    asig_output_destroy(&b);
    asig_output_destroy(&a);
    asig_multi_output_destroy(&producer);
    asig_server_destroy(&server);
}

static void test_failures_and_resize(void)
{
    assert(asig_multi_output_size_is_valid(7, 3));
    assert(!asig_multi_output_size_is_valid(0, 3));
    assert(!asig_multi_output_size_is_valid(-1, 3));
    assert(!asig_multi_output_size_is_valid(7, 0));
    assert(!asig_multi_output_size_is_valid(1, SIZE_MAX / sizeof(asig_stream) + 1));
    size_t excessive_outputs = SIZE_MAX / sizeof(asig_sample) / (size_t)INT_MAX + 1;
    assert(!asig_multi_output_size_is_valid(INT_MAX, excessive_outputs));

    asig_sample data[7] = {0};
    asig_stream input;
    asig_stream_init(&input, 7, data, NULL, NULL);
    for (int failure = 0; failure <= 3; failure++)
    {
        allocation_state state = {failure, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_fft fft;
        asig_status status = asig_fft_init(&fft, 48000, 7, &input, 16, 3, ASIG_WINDOW_HANN, &allocator);
        assert(status == (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        if (status == ASIG_OK)
        {
            const asig_stream *real = asig_fft_get_output(&fft, ASIG_FFT_REAL);
            asig_sample *storage = fft.storage;
            int count = fft.incount;
            state.remaining = 0;
            assert(asig_fft_set_size(&fft, 32, 4) == ASIG_OUT_OF_MEMORY);
            assert(fft.size == 16 && fft.storage == storage && fft.incount == count);
            assert(asig_fft_set_size(&fft, 3, 0) == ASIG_INVALID_ARGUMENT);
            assert(asig_fft_set_size(&fft, 16, 16) == ASIG_INVALID_ARGUMENT);
            state.remaining = 10;
            assert(asig_fft_set_size(&fft, 32, 4) == ASIG_OK);
            assert(real == asig_fft_get_output(&fft, ASIG_FFT_REAL));
            int calls = state.calls;
            for (int i = 0; i < 20; i++)
            {
                asig_fft_process(&fft);
            }

            assert(state.calls == calls);
        }

        asig_fft_destroy(&fft);
        asig_fft_destroy(&fft);
        assert(state.live == 0);
    }

    for (int failure = 0; failure <= 2; failure++)
    {
        allocation_state state = {failure, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_ifft ifft;
        asig_status status = asig_ifft_init(&ifft, 48000, 7, &input, &input, 16, 3, ASIG_WINDOW_HANN, &allocator);
        assert(status == (failure < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        if (status == ASIG_OK)
        {
            asig_sample *storage = ifft.storage;
            state.remaining = 0;
            assert(asig_ifft_set_size(&ifft, 32, 4) == ASIG_OUT_OF_MEMORY);
            assert(ifft.size == 16 && ifft.storage == storage);
            int calls = state.calls;
            for (int i = 0; i < 20; i++)
            {
                asig_ifft_process(&ifft);
            }

            assert(state.calls == calls);
        }

        asig_ifft_destroy(&ifft);
        asig_ifft_destroy(&ifft);
        assert(state.live == 0);
    }
}

static void test_analysis_boundaries(void)
{
    int blocks[] = {1, 7, 17};
    for (int n = 2; n <= 32; n *= 2)
    {
        for (int b = 0; b < 3; b++)
        {
            int frames = blocks[b];
            for (int hop = 0; hop < n; hop += n / 2)
            {
                asig_sample input[17] = {0};
                asig_stream source;
                asig_stream_init(&source, frames, input, NULL, NULL);
                asig_fft fft;
                assert(asig_fft_init(&fft, 48000, frames, &source, n, hop, ASIG_WINDOW_RECTANGULAR, NULL) == ASIG_OK);
                double expected[51] = {0}, frame[32] = {0}, packed[32] = {0};
                int count = -hop;
                for (int block = 0; block < 20; block++)
                {
                    for (int i = 0; i < frames; i++)
                    {
                        input[i] = (asig_sample)(sin(.37 * (block * frames + i)));
                        if (count >= 0)
                        {
                            frame[count] = input[i];
                            if (count < n / 2)
                            {
                                expected[i] = packed[count];
                                expected[i + frames] = count ? packed[n - count] : 0;
                            }
                            else if (count == n / 2)
                            {
                                /* Nyquist imaginary retains this block slot's prior value. */
                                expected[i] = packed[count];
                            }
                            else
                            {
                                expected[i] = expected[i + frames] = 0;
                            }

                            expected[i + frames * 2] = count;
                        }

                        count++;
                        if (count == n)
                        {
                            count = 0;
                            for (int k = 0; k <= n / 2; k++)
                            {
                                double real = 0, imag = 0;
                                for (int j = 0; j < n; j++)
                                {
                                    double phase = 2 * 3.14159265358979323846 * j * k / n;
                                    real += frame[j] * cos(phase) / n;
                                    imag -= frame[j] * sin(phase) / n;
                                }

                                packed[k] = real;
                                if (k > 0 && k < n / 2)
                                {
                                    packed[n - k] = imag;
                                }
                            }
                        }
                    }

                    asig_fft_process(&fft);
                    assert(fft.incount == count);
                    for (int i = 0; i < frames * 3; i++)
                    {
                        near(fft.base.samples[i], expected[i]);
                    }
                }

                asig_fft_destroy(&fft);
            }
        }
    }
}

static void test_synthesis_boundaries(void)
{
    asig_sample real[7] = {1, 1, 1, 1, 1, 1, 1}, imag[7] = {0};
    asig_stream rs, is;
    asig_stream_init(&rs, 7, real, NULL, NULL);
    asig_stream_init(&is, 7, imag, NULL, NULL);
    for (int n = 2; n <= 32; n *= 2)
    {
        asig_ifft inverse;
        int hop = n - 1;
        assert(asig_ifft_init(&inverse, 48000, 7, &rs, &is, n, hop, ASIG_WINDOW_RECTANGULAR, NULL) == ASIG_OK);
        int count = -hop, ready = 0;
        double retained[7] = {0};
        asig_object_set_add(&inverse.base, .25);
        for (int block = 0; block < 20; block++)
        {
            for (int i = 0; i < 7; i++)
            {
                if (count >= 0)
                {
                    retained[i] = ready && count == 0 ? n : 0;
                }

                /* Output arithmetic also runs on skipped startup slots. */
                retained[i] += .25;
                count++;
                if (count == n)
                {
                    count = 0;
                    ready = 1;
                }
            }

            asig_ifft_process(&inverse);
            for (int i = 0; i < 7; i++)
            {
                near(inverse.base.data[i], retained[i]);
            }
        }

        asig_ifft_destroy(&inverse);
    }
}

static void test_special_values(void)
{
    asig_sample real[4] = {0, -0.0, NAN, INFINITY};
    asig_sample imag[4] = {-0.0, -0.0, 1, 1};
    asig_stream rs, is;
    asig_stream_init(&rs, 4, real, NULL, NULL);
    asig_stream_init(&is, 4, imag, NULL, NULL);
    asig_car_to_pol polar;
    assert(asig_car_to_pol_init(&polar, 48000, 4, &rs, &is, NULL) == ASIG_OK);
    asig_car_to_pol_process(&polar);
    assert(polar.base.outputs[0].data[0] == 0);
    assert(signbit(polar.base.outputs[1].data[0]));
    near(polar.base.outputs[1].data[1], -3.14159265358979323846);
    assert(isnan(polar.base.outputs[0].data[2]));
    assert(isnan(polar.base.outputs[1].data[2]));
    assert(isinf(polar.base.outputs[0].data[3]));
    assert(polar.base.outputs[1].data[3] == 0);
    asig_car_to_pol_destroy(&polar);

    real[0] = -2;
    real[1] = INFINITY;
    real[2] = 0;
    imag[0] = imag[1] = 0;
    imag[2] = NAN;
    asig_pol_to_car cartesian;
    assert(asig_pol_to_car_init(&cartesian, 48000, 4, &rs, &is, NULL) == ASIG_OK);
    asig_pol_to_car_process(&cartesian);
    assert(cartesian.base.outputs[0].data[0] == -2);
    assert(cartesian.base.outputs[1].data[0] == 0 && signbit(cartesian.base.outputs[1].data[0]));
    assert(isinf(cartesian.base.outputs[0].data[1]));
    assert(isnan(cartesian.base.outputs[1].data[1]));
    assert(isnan(cartesian.base.outputs[0].data[2]));
    asig_pol_to_car_destroy(&cartesian);
}

int main(void)
{
    test_kernel();
    test_analysis_boundaries();
    test_synthesis_boundaries();
    test_special_values();

    test_pair_and_views();
    test_single_processing();
    test_failures_and_resize();
    return 0;
}
