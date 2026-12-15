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

#include <stdio.h>

int main(void)
{
    asig_server server = {0};
    asig_sine sine = {0};
    asig_fft fft = {0};
    asig_car_to_pol polar = {0};
    asig_pol_to_car cartesian = {0};
    asig_output magnitude = {0};
    asig_ifft inverse = {0};
    int result = 1;
    if (asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, 48000, 7, 1) != ASIG_OK ||
        asig_sine_init_from_server(&sine, &server, NULL) != ASIG_OK ||
        asig_fft_init_from_server(&fft, &server, &sine.base.stream, 32, 0, ASIG_WINDOW_HANN, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    const asig_stream *real = asig_fft_get_output(&fft, ASIG_FFT_REAL);
    const asig_stream *imag = asig_fft_get_output(&fft, ASIG_FFT_IMAG);
    if (asig_car_to_pol_init_from_server(&polar, &server, real, imag, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    const asig_stream *mag = asig_car_to_pol_get_output(&polar, ASIG_CAR_TO_POL_MAG);
    const asig_stream *angle = asig_car_to_pol_get_output(&polar, ASIG_CAR_TO_POL_ANGLE);
    if (asig_pol_to_car_init_from_server(&cartesian, &server, mag, angle, NULL) != ASIG_OK ||
        asig_output_init(&magnitude, 48000, 7, mag, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    real = asig_pol_to_car_get_output(&cartesian, ASIG_POL_TO_CAR_REAL);
    imag = asig_pol_to_car_get_output(&cartesian, ASIG_POL_TO_CAR_IMAG);
    if (asig_ifft_init_from_server(&inverse, &server, real, imag, 32, 0, ASIG_WINDOW_HANN, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    /* Register producers once, before consumers; raw component descriptors are never registered. */
    asig_stream *streams[] = {
        &sine.base.stream, &fft.base.stream, &polar.base.stream,
        &cartesian.base.stream, &magnitude.base.stream, &inverse.base.stream
    };
    for (size_t i = 0; i < sizeof(streams) / sizeof(*streams); i++)
    {
        if (asig_server_add(&server, streams[i]) != ASIG_OK)
        {
            goto cleanup;
        }

        asig_stream_start(streams[i], 0, 0, 0, 0);
    }

    float output[7];
    asig_sample peak_magnitude = 0;
    for (int i = 0; i < 32; i++)
    {
        asig_server_process(&server, output, NULL, NULL);
        for (int sample = 0; sample < 7; sample++)
        {
            if (magnitude.base.data[sample] > peak_magnitude)
            {
                peak_magnitude = magnitude.base.data[sample];
            }
        }
    }

    if (peak_magnitude <= 0)
    {
        goto cleanup;
    }

    printf("FFT -> magnitude/angle -> real/imag -> IFFT; peak magnitude %.6f\n", (double)peak_magnitude);
    result = 0;

cleanup:
    asig_ifft_destroy(&inverse);
    asig_output_destroy(&magnitude);
    asig_pol_to_car_destroy(&cartesian);
    asig_car_to_pol_destroy(&polar);
    asig_fft_destroy(&fft);
    asig_sine_destroy(&sine);
    asig_server_destroy(&server);
    return result;
}
