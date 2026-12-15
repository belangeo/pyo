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

#include "table.h"

#include <math.h>
#include <string.h>

/* Match sample-precision math used by table operations. */
#ifdef ASIG_USE_DOUBLE
#define TABLE_POW pow
#define TABLE_COS cos
#define TABLE_SIN sin
#define TABLE_SQRT sqrt
#define TABLE_ABS fabs
#else
#define TABLE_POW powf
#define TABLE_COS cosf
#define TABLE_SIN sinf
#define TABLE_SQRT sqrtf
#define TABLE_ABS fabsf
#endif // ASIG_USE_DOUBLE

int asig_table_size_is_valid(size_t size)
{
    return size > 0 && size <= PTRDIFF_MAX && size <= SIZE_MAX / sizeof(asig_sample) - 1;
}

void asig_table_init(asig_table *table, asig_sample *data, size_t size, double sampling_rate)
{
    memset(table, 0, sizeof(*table));
    table->data = data;
    table->size = size;
    table->sampling_rate = sampling_rate;
}

void asig_table_set(asig_table *table, const asig_sample *data)
{
    memmove(table->data, data, table->size * sizeof(*data));
    table->data[table->size] = table->data[0];
}

void asig_table_copy(
    asig_table *table,
    const asig_table *source,
    size_t source_pos,
    size_t destination_pos,
    size_t length
)
{
    if (destination_pos > table->size || length > table->size - destination_pos)
    {
        return;
    }

    for (size_t i = 0; i < length; i++)
    {
        table->data[destination_pos + i] = source->data[source_pos + i];
    }
}

void asig_table_arithmetic(
    asig_table *table,
    const asig_sample *data,
    size_t length,
    double scalar,
    asig_table_operation operation
)
{
    size_t count = data && length < table->size ? length : table->size;
    asig_sample value = (asig_sample)scalar;
    for (size_t i = 0; i < count; i++)
    {
        asig_sample operand = data ? data[i] : value;
        if (operation == ASIG_TABLE_DIV)
        {
            if (operand >= 0 && operand < 1.0e-24)
            {
                operand = (asig_sample)1.0e-24;
            }
            else if (operand < 0 && operand > -1.0e-24)
            {
                operand = (asig_sample)-1.0e-24;
            }
        }

        switch (operation)
        {
            case ASIG_TABLE_ADD:
                table->data[i] += operand;
                break;
            case ASIG_TABLE_SUB:
                table->data[i] -= operand;
                break;
            case ASIG_TABLE_MUL:
                table->data[i] *= operand;
                break;
            case ASIG_TABLE_DIV:
                table->data[i] /= operand;
                break;
        }
    }

    table->data[table->size] = table->data[0];
}

void asig_table_arithmetic_values(
    asig_table *table,
    const double *values,
    size_t length,
    asig_table_operation operation
)
{
    size_t count = length < table->size ? length : table->size;
    for (size_t i = 0; i < count; i++)
    {
        switch (operation)
        {
            case ASIG_TABLE_ADD:
                table->data[i] = (asig_sample)(table->data[i] + values[i]);
                break;
            case ASIG_TABLE_SUB:
                table->data[i] = (asig_sample)(table->data[i] - values[i]);
                break;
            case ASIG_TABLE_MUL:
                table->data[i] = (asig_sample)(table->data[i] * values[i]);
                break;
            case ASIG_TABLE_DIV:
            {
                asig_sample operand = (asig_sample)values[i];
                if (operand >= 0 && operand < 1.0e-24)
                {
                    operand = (asig_sample)1.0e-24;
                }
                else if (operand < 0 && operand > -1.0e-24)
                {
                    operand = (asig_sample)-1.0e-24;
                }

                table->data[i] /= operand;
                break;
            }
        }
    }

    table->data[table->size] = table->data[0];
}

void asig_table_reset(asig_table *table)
{
    memset(table->data, 0, table->size * sizeof(*table->data));
}

void asig_table_normalize(asig_table *table, asig_sample level)
{
    asig_sample minimum = table->data[0], maximum = minimum;
    for (size_t i = 1; i < table->size; i++)
    {
        if (minimum > table->data[i])
        {
            minimum = table->data[i];
        }

        if (maximum < table->data[i])
        {
            maximum = table->data[i];
        }
    }

    asig_sample peak = minimum * minimum > maximum * maximum ? TABLE_ABS(minimum) : TABLE_ABS(maximum);
    if (peak > 0)
    {
        asig_sample ratio = level / peak;
        for (size_t i = 0; i <= table->size; i++)
        {
            table->data[i] *= ratio;
        }
    }
}

void asig_table_remove_dc(asig_table *table)
{
    asig_sample previous_input = 0, previous_output = 0;
    for (size_t i = 0; i <= table->size; i++)
    {
        asig_sample input = table->data[i];
        table->data[i] = previous_output = (asig_sample)(input - previous_input + 0.995 * previous_output);
        previous_input = input;
    }
}

void asig_table_reverse(asig_table *table)
{
    for (size_t i = 0; i < table->size / 2; i++)
    {
        size_t end = table->size - 1 - i;
        asig_sample value = table->data[i];
        table->data[i] = table->data[end];
        table->data[end] = value;
    }

    table->data[table->size] = table->data[0];
}

void asig_table_invert(asig_table *table)
{
    for (size_t i = 0; i <= table->size; i++)
    {
        table->data[i] = -table->data[i];
    }
}

void asig_table_rectify(asig_table *table)
{
    for (size_t i = 0; i <= table->size; i++)
    {
        if (table->data[i] < 0)
        {
            table->data[i] = -table->data[i];
        }
    }
}

void asig_table_bipolar_gain(asig_table *table, asig_sample positive, asig_sample negative)
{
    for (size_t i = 0; i <= table->size; i++)
    {
        table->data[i] *= table->data[i] < 0 ? negative : positive;
    }
}

void asig_table_power(asig_table *table, asig_sample exponent)
{
    for (size_t i = 0; i <= table->size; i++)
    {
        asig_sample value = TABLE_POW(table->data[i], exponent);
        if (table->data[i] < 0 && value > 0)
        {
            value = -value;
        }

        table->data[i] = value;
    }
}

void asig_table_lowpass(asig_table *table, asig_sample frequency, double sampling_rate)
{
    asig_sample b = (asig_sample)(2.0 - TABLE_COS((asig_sample)(6.283185307179586 * frequency / sampling_rate)));
    asig_sample c = b - TABLE_SQRT((asig_sample)(b * b - 1.0));
    asig_sample previous = 0;
    for (size_t i = 0; i <= table->size; i++)
    {
        asig_sample input = table->data[i];
        table->data[i] = previous = input + (previous - input) * c;
    }
}

void asig_table_fade(
    asig_table *table,
    asig_sample duration,
    asig_table_fade_shape shape,
    int fade_out,
    double sampling_rate
)
{
    double rounded = duration * sampling_rate + 0.5;
    if (!isfinite(rounded) || rounded < 1 || rounded >= table->size)
    {
        return;
    }

    size_t samples = (size_t)rounded;
    asig_sample increment = (asig_sample)(1.0 / samples);
    for (size_t i = 0; i < samples; i++)
    {
        size_t index = fade_out ? table->size - 1 - i : i;
        switch (shape)
        {
            case ASIG_TABLE_FADE_SQRT:
                table->data[index] = table->data[index] * TABLE_SQRT(increment * i);
                break;
            case ASIG_TABLE_FADE_SINE:
                table->data[index] = table->data[index] * TABLE_SIN((asig_sample)(increment * i * 3.141592653589793 * 0.5));
                break;
            case ASIG_TABLE_FADE_SQUARED:
                table->data[index] = table->data[index] * TABLE_POW(increment * i, 2.0);
                break;
            case ASIG_TABLE_FADE_LINEAR:
            default:
                table->data[index] = table->data[index] * increment * i;
                break;
        }
    }
}

void asig_table_rotate(asig_table *table, ptrdiff_t position)
{
    ptrdiff_t offset = -(position % (ptrdiff_t)table->size);
    size_t split = offset < 0 ? table->size - (size_t)(-offset) : (size_t)offset;

    asig_table_reverse(table);
    for (size_t i = 0; i < split / 2; i++)
    {
        size_t end = split - 1 - i;
        asig_sample value = table->data[i];
        table->data[i] = table->data[end];
        table->data[end] = value;
    }

    for (size_t i = 0; i < (table->size - split) / 2; i++)
    {
        size_t index = split + i;
        size_t end = table->size - 1 - i;
        asig_sample value = table->data[index];
        table->data[index] = table->data[end];
        table->data[end] = value;
    }

    table->data[table->size] = table->data[0];
}

void asig_table_record_chunk(asig_table *table, const asig_sample *data, int frames)
{
    for (int i = 0; i < frames; i++)
    {
        table->data[table->pointer] = data[i] + table->data[table->pointer] * table->feedback;
        table->pointer++;
        if (table->pointer == table->size)
        {
            table->pointer = 0;
            table->data[table->size] = table->data[0];
        }
    }
}
