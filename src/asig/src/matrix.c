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

#include "matrix.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Keep numerical functions at the selected sample precision. */
#ifdef ASIG_USE_DOUBLE
#define MATRIX_SIN sin
#define MATRIX_FMOD fmod
#define MATRIX_ABS fabs
#else
#define MATRIX_SIN sinf
#define MATRIX_FMOD fmodf
#define MATRIX_ABS fabsf
#endif // ASIG_USE_DOUBLE

int asig_matrix_size_is_valid(size_t width, size_t height)
{
    return width > 0 && height > 0 && width < INT_MAX && height < INT_MAX &&
        width <= INT_MAX / height && height + 1 <= SIZE_MAX / sizeof(asig_sample *) &&
        width + 1 <= SIZE_MAX / sizeof(asig_sample) / (height + 1);
}

int asig_matrix_is_valid(const asig_matrix *self)
{
    return self && self->data && asig_matrix_size_is_valid(self->width, self->height);
}

void asig_matrix_set(asig_matrix *self, const asig_sample *values)
{
    for (size_t y = 0; y < self->height; y++)
    {
        memcpy(self->data[y], values + y * self->width, self->width * sizeof(*values));
    }
}

void asig_matrix_put(asig_matrix *self, size_t x, size_t y, asig_sample value)
{
    if (x >= self->width || y >= self->height)
    {
        return;
    }

    self->data[y][x] = value;
    if (x == 0 && y == 0)
    {
        self->data[self->height][self->width] = value;
    }
    else if (x == 0)
    {
        self->data[y][self->width] = value;
    }
    else if (y == 0)
    {
        self->data[self->height][x] = value;
    }
}

asig_sample asig_matrix_get(const asig_matrix *self, size_t x, size_t y)
{
    if (x >= self->width || y >= self->height)
    {
        return 0;
    }

    return self->data[y][x];
}

/* Wrap a finite scaled coordinate without rounding a negative remainder to the endpoint. */
static asig_sample wrap_position(asig_sample position, size_t length)
{
    asig_sample size = (asig_sample)length;
    if (position < 0)
    {
        position += size;
    }
    else if (position >= size)
    {
        position -= size;
    }

    if (position < 0 || position >= size)
    {
        position = MATRIX_FMOD(position, size);
        if (position < 0)
        {
            position += size;
        }

        if (position >= size)
        {
            position = 0;
        }
    }

    return position;
}

asig_sample asig_matrix_interpolate(const asig_matrix *self, asig_sample x, asig_sample y)
{
    asig_sample xpos = x * (asig_sample)self->width;
    asig_sample ypos = y * (asig_sample)self->height;
    if (!isfinite(xpos) || !isfinite(ypos))
    {
        return 0;
    }

    xpos = wrap_position(xpos, self->width);
    ypos = wrap_position(ypos, self->height);
    size_t xi = (size_t)xpos;
    size_t yi = (size_t)ypos;
    asig_sample xf = xpos - (asig_sample)xi;
    asig_sample yf = ypos - (asig_sample)yi;
    asig_sample x1 = self->data[yi][xi];
    asig_sample x2 = self->data[yi + 1][xi];
    asig_sample x3 = self->data[yi][xi + 1];
    asig_sample x4 = self->data[yi + 1][xi + 1];
    return x1 * (1 - yf) * (1 - xf) + x2 * yf * (1 - xf) + x3 * (1 - yf) * xf + x4 * yf * xf;
}

void asig_matrix_normalize(asig_matrix *self, asig_sample level)
{
    asig_sample minimum = self->data[0][0], maximum = minimum;
    for (size_t y = 1; y < self->height; y++)
    {
        for (size_t x = 1; x < self->width; x++)
        {
            if (minimum > self->data[y][x])
            {
                minimum = self->data[y][x];
            }

            if (maximum < self->data[y][x])
            {
                maximum = self->data[y][x];
            }
        }
    }

    asig_sample peak = minimum * minimum > maximum * maximum ? MATRIX_ABS(minimum) : MATRIX_ABS(maximum);
    if (peak > 0)
    {
        asig_sample ratio = level / peak;
        for (size_t y = 0; y <= self->height; y++)
        {
            for (size_t x = 0; x <= self->width; x++)
            {
                self->data[y][x] *= ratio;
            }
        }
    }
}

size_t asig_matrix_blur_scratch_size(const asig_matrix *self)
{
    if (self->width < 3 || self->height < 3)
    {
        return 0;
    }

    return 3 * (self->width - 2);
}

/* Apply normalized Gaussian weights while preserving constant samples exactly. */
static asig_sample gaussian_average(asig_sample left, asig_sample center, asig_sample right)
{
    if (left == center && right == center)
    {
        return center;
    }

    return (asig_sample)((left * 0.25 + right * 0.25) + center * 0.5);
}

void asig_matrix_blur(asig_matrix *self, asig_sample *scratch)
{
    if (asig_matrix_blur_scratch_size(self) == 0)
    {
        return;
    }

    size_t width = self->width, last_x = width - 1, last_y = self->height - 1;
    size_t columns = width - 2;
    asig_sample *previous = scratch;
    asig_sample *current = previous + columns;
    asig_sample *next = current + columns;
    const asig_sample *top = self->data[0];
    const asig_sample *first = self->data[1];
    for (size_t x = 1; x < last_x; x++)
    {
        previous[x - 1] = gaussian_average(top[x - 1], top[x], top[x + 1]);
        current[x - 1] = gaussian_average(first[x - 1], first[x], first[x + 1]);
    }

    for (size_t y = 1; y < last_y; y++)
    {
        const asig_sample *input = self->data[y + 1];
        asig_sample *output = self->data[y];
        for (size_t x = 1; x < last_x; x++)
        {
            next[x - 1] = gaussian_average(input[x - 1], input[x], input[x + 1]);
        }

        for (size_t x = 1; x < last_x; x++)
        {
            size_t index = x - 1;
            output[x] = gaussian_average(previous[index], current[index], next[index]);
        }

        asig_sample *reusable = previous;
        previous = current;
        current = next;
        next = reusable;
    }
}

void asig_matrix_boost(asig_matrix *self, asig_sample minimum, asig_sample maximum, asig_sample boost)
{
    float midpoint = (float)((minimum + maximum) * 0.5);
    for (size_t y = 0; y < self->height; y++)
    {
        for (size_t x = 0; x < self->width; x++)
        {
            asig_sample value = self->data[y][x];
            value += (value - midpoint) * boost;
            self->data[y][x] = value < minimum ? minimum : value > maximum ? maximum : value;
        }
    }
}

void asig_matrix_sine_terrain(asig_matrix *self, asig_sample frequency, asig_sample phase)
{
    asig_sample xfreq = (asig_sample)(6.283185307179586 * frequency);
    asig_sample step = (asig_sample)(1.0 / self->width);
    for (size_t y = 0; y < self->height; y++)
    {
        asig_sample xphase = MATRIX_SIN((asig_sample)y * phase);
        for (size_t x = 0; x < self->width; x++)
        {
            self->data[y][x] = MATRIX_SIN(xfreq * (asig_sample)x * step + xphase);
        }
    }
}

void asig_matrix_record_chunk(asig_matrix *self, const asig_sample *input, int frames)
{
    self->x_pointer %= self->width;
    self->y_pointer %= self->height;
    for (int i = 0; i < frames; i++)
    {
        self->data[self->y_pointer][self->x_pointer++] = input[i];
        if (self->x_pointer == 0 && self->y_pointer == 0)
        {
            self->data[self->height][self->width] = self->data[self->y_pointer][self->x_pointer];
        }
        else if (self->x_pointer == 0)
        {
            self->data[self->y_pointer][self->width] = self->data[self->y_pointer][self->x_pointer];
        }
        else if (self->y_pointer == 0)
        {
            self->data[self->height][self->x_pointer] = self->data[self->y_pointer][self->x_pointer];
        }

        if (self->x_pointer >= self->width)
        {
            self->x_pointer = 0;
            self->y_pointer++;
            if (self->y_pointer >= self->height)
            {
                self->y_pointer = 0;
            }
        }
    }
}
