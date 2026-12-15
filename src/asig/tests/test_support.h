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

#ifndef ASIG_TEST_SUPPORT_H
#define ASIG_TEST_SUPPORT_H

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include "asig.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A small block fixture with separate signal and audio-control storage. */
typedef struct
{
    asig_sample input[64];
    asig_sample control[64];
    asig_stream source;
    asig_stream parameter;
} test_signals;

/* Prepare borrowed streams without allocating or introducing scheduling dependencies. */
static inline void test_signals_init(test_signals *signals, int frames)
{
    memset(signals, 0, sizeof(*signals));
    asig_stream_init(&signals->source, frames, signals->input, NULL, NULL);
    asig_stream_init(&signals->parameter, frames, signals->control, NULL, NULL);
}

/* Match analytic comparison tolerances to the public sample precision. */
#ifdef ASIG_USE_DOUBLE
#define ASIG_TEST_TOLERANCE 1e-10
#else
#define ASIG_TEST_TOLERANCE 2e-5
#endif // ASIG_USE_DOUBLE

/* Compare mathematical expectations with a tolerance suitable for either precision. */
static inline void test_close(double actual, double expected)
{
    if (!isfinite(actual) || fabs(actual - expected) > ASIG_TEST_TOLERANCE * (1 + fabs(expected)))
    {
        fprintf(stderr, "expected %.17g, got %.17g\n", expected, actual);
        abort();
    }
}

/* Require a complete block to have the specified value. */
static inline void test_constant(const asig_sample *data, int frames, double expected)
{
    for (int i = 0; i < frames; i++)
    {
        test_close(data[i], expected);
    }
}

/* Two independent spectra with one populated sinusoidal bin and valid frame markers. */
typedef struct
{
    asig_sample magnitude[2][8];
    asig_sample frequency[2][8];
    asig_sample *magnitude_rows[2];
    asig_sample *frequency_rows[2];
    int count[4];
    asig_pv_stream stream;
} test_pv_frame;

/* Construct a borrowed spectral descriptor, keeping all state within the fixture. */
static inline void test_pv_frame_init(test_pv_frame *frame, asig_sample amplitude, asig_sample frequency)
{
    memset(frame, 0, sizeof(*frame));
    for (int row = 0; row < 2; row++)
    {
        frame->magnitude_rows[row] = frame->magnitude[row];
        frame->frequency_rows[row] = frame->frequency[row];
        frame->magnitude[row][1] = amplitude;
        for (int bin = 0; bin < 8; bin++)
        {
            frame->frequency[row][bin] = bin * frequency;
        }
    }

    for (int i = 0; i < 4; i++)
    {
        frame->count[i] = 12 + i;
    }

    frame->stream.sr = 8000;
    frame->stream.bufsize = 4;
    frame->stream.size = 16;
    frame->stream.overlaps = 2;
    frame->stream.magn = frame->magnitude_rows;
    frame->stream.freq = frame->frequency_rows;
    frame->stream.count = frame->count;
    frame->stream.valid = 1;
}

#endif // ASIG_TEST_SUPPORT_H
