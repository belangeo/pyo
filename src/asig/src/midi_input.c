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

#include "midi_input.h"

#include <limits.h>
#include <math.h>

/* Saturate signed timestamp differences before any narrowing conversion. */
static long subtract_time(long first, long second)
{
    if (second > 0 && first < LONG_MIN + second)
    {
        return LONG_MIN;
    }

    if (second < 0 && first > LONG_MAX + second)
    {
        return LONG_MAX;
    }

    return first - second;
}

/* Bound floating clock conversion to the platform timestamp range. */
static long clock_to_long(double value)
{
    if (value >= (double)LONG_MAX)
    {
        return LONG_MAX;
    }

    if (value <= (double)LONG_MIN || isnan(value))
    {
        return LONG_MIN;
    }

    return (long)value;
}

int asig_midi_input_is_valid(const asig_midi_input *self)
{
    return self && self->count <= INT_MAX && self->count <= self->capacity &&
        (!self->capacity || self->events);
}

int asig_midi_input_position(const asig_midi_input *self, long timestamp, double sample_rate, int frames)
{
    if (!self || !isfinite(sample_rate) || sample_rate <= 0 || frames <= 0)
    {
        return 0;
    }

    if (self->sample_offsets)
    {
        return timestamp <= 0 ? 0 : timestamp >= frames ? frames - 1 : (int)timestamp;
    }

    long real_time = subtract_time(timestamp, self->timestamp_offset);
    if (real_time < 0)
    {
        return 0;
    }

    long elapsed = clock_to_long(self->elapsed_samples / sample_rate * 1000);
    long duration = clock_to_long(frames / sample_rate * 1000);
    long milliseconds = subtract_time(real_time, subtract_time(elapsed, duration));
    double position = milliseconds * .001 * sample_rate;
    if (position <= 0 || isnan(position))
    {
        return 0;
    }

    if (position >= frames)
    {
        return frames - 1;
    }

    return (int)position;
}

int asig_midi_status(long message)
{
    return (int)((unsigned long)message & 255);
}

int asig_midi_data1(long message)
{
    return (int)(((unsigned long)message >> 8) & 255);
}

int asig_midi_data2(long message)
{
    return (int)(((unsigned long)message >> 16) & 255);
}

long asig_midi_pack(int status, int first, int second)
{
    return (long)(((uint32_t)status & 255) | (((uint32_t)first & 255) << 8) | (((uint32_t)second & 255) << 16));
}
