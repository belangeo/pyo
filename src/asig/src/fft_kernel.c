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

#include "fft_kernel.h"

#include <limits.h>
#include <math.h>

/* Match the selected sample precision in trigonometric preparation. */
#ifdef ASIG_USE_DOUBLE
#define FFT_COS cos
#define FFT_SIN sin
#else
#define FFT_COS cosf
#define FFT_SIN sinf
#endif // ASIG_USE_DOUBLE

int asig_fft_size_is_valid(int size)
{
    return size >= 2 && size <= INT_MAX / 8 && (size & (size - 1)) == 0 &&
        (size_t)size <= (SIZE_MAX / sizeof(asig_sample) - 4) / 4;
}

/* Validate pointers and sizes before entering unchecked numerical loops. */
static int valid_buffers(asig_sample *data, asig_sample *output, int size, asig_sample **twiddle)
{
    if (!data || !output || !twiddle || !asig_fft_size_is_valid(size))
    {
        return 0;
    }

    for (int i = 0; i < 4; i++)
    {
        if (!twiddle[i])
        {
            return 0;
        }
    }

    return 1;
}

asig_status asig_fft_compute_twiddle(asig_sample **twiddle, int size)
{
    if (!twiddle || !asig_fft_size_is_valid(size))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (int row = 0; row < 4; row++)
    {
        if (!twiddle[row])
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    /* Slot zero is unused; small transforms need no twiddle writes. */
    /* pre-compute split-radix twiddle factors in 2d array of length [4][size>>3] */
    int j;
    int n8 = size >> 3;
    asig_sample e = (asig_sample)(2.0 * 3.14159265358979323846 / size);
    asig_sample a = e;
    asig_sample a3;

    for (j = 2; j <= n8; j++)
    {
        a3 = 3 * a;
        twiddle[0][j - 1] = FFT_COS(a);
        twiddle[1][j - 1] = FFT_SIN(a);
        twiddle[2][j - 1] = FFT_COS(a3);
        twiddle[3][j - 1] = FFT_SIN(a3);
        a = j * e;
    }

    return ASIG_OK;
}

asig_status asig_fft_forward(asig_sample *data, asig_sample *outdata, int n, asig_sample **twiddle)
{
    if (!valid_buffers(data, outdata, n, twiddle))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int i, j, k, i5, i6, i7, i8, i0, id, i1, i2, i3, i4, n2, n4, n8;
    int pas, pos;
    asig_sample t1, t2, t3, t4, t5, t6, ss1, ss3, cc1, cc3, sqrt2;

    sqrt2 = (asig_sample)1.4142135623730951; /* sqrt(2.0) */
    n4 = n - 1;

    /* data shuffling */
    for (i = 0, j = 0, n2 = n / 2; i < n4 ; i++)
    {
        if (i < j)
        {
            t1 = data[j];
            data[j] = data[i];
            data[i] = t1;
        }

        k = n2;

        while (k <= j)
        {
            j -= k;
            k >>= 1;
        }

        j += k;
    }

    /* length two butterflies */
    i0 = 0;
    id = 4;

    do
    {
        for (; i0 < n4; i0 += id)
        {
            i1 = i0 + 1;
            t1 = data[i0];
            data[i0] = t1 + data[i1];
            data[i1] = t1 - data[i1];
        }

        id <<= 1;
        i0 = id - 2;
        id <<= 1;
    }
    while ( i0 < n4 );

    /* L shaped butterflies */
    n2 = 2;

    for (k = n; k > 2; k >>= 1)
    {
        n2 <<= 1; /* power of two from 4 to n */
        n4 = n2 >> 2;
        n8 = n2 >> 3;
        pas = n / n2;
        i1 = 0;
        id = n2 << 1;

        do
        {
            for (; i1 < n; i1 += id)
            {
                i2 = i1 + n4;
                i3 = i2 + n4;
                i4 = i3 + n4;
                t1 = data[i4] + data[i3];
                data[i4] -= data[i3];
                data[i3] = data[i1] - t1;
                data[i1] += t1;

                if (n4 != 1)
                {
                    i0 = i1 + n8;
                    i2 += n8;
                    i3 += n8;
                    i4 += n8;
                    t1 = (data[i3] + data[i4]) / sqrt2;
                    t2 = (data[i3] - data[i4]) / sqrt2;
                    data[i4] = data[i2] - t1;
                    data[i3] = -data[i2] - t1;
                    data[i2] = data[i0] - t2;
                    data[i0] += t2;
                }
            }

            id <<= 1;
            i1 = id - n2;
            id <<= 1;
        }
        while ( i1 < n );

        for (j = 2; j <= n8; j++)
        {
            pos = (j - 1) * pas;
            cc1 = twiddle[0][pos];
            ss1 = twiddle[1][pos];
            cc3 = twiddle[2][pos];
            ss3 = twiddle[3][pos];
            i = 0;
            id = n2 << 1;

            do
            {
                for (; i < n; i += id)
                {
                    i1 = i + j - 1;
                    i2 = i1 + n4;
                    i3 = i2 + n4;
                    i4 = i3 + n4;
                    i5 = i + n4 - j + 1;
                    i6 = i5 + n4;
                    i7 = i6 + n4;
                    i8 = i7 + n4;
                    t1 = data[i3] * cc1 + data[i7] * ss1;
                    t2 = data[i7] * cc1 - data[i3] * ss1;
                    t3 = data[i4] * cc3 + data[i8] * ss3;
                    t4 = data[i8] * cc3 - data[i4] * ss3;
                    t5 = t1 + t3;
                    t6 = t2 + t4;
                    t3 = t1 - t3;
                    t4 = t2 - t4;
                    t2 = data[i6] + t6;
                    data[i3] = t6 - data[i6];
                    data[i8] = t2;
                    t2 = data[i2] - t3;
                    data[i7] = -data[i2] - t3;
                    data[i4] = t2;
                    t1 = data[i1] + t5;
                    data[i6] = data[i1] - t5;
                    data[i1] = t1;
                    t1 = data[i5] + t4;
                    data[i5] -= t4;
                    data[i2] = t1;
                }

                id <<= 1;
                i = id - n2;
                id <<= 1;
            }
            while(i < n);
        }
    }

    /* division with array length */
    for (i = 0; i < n; i++)
    {
        outdata[i] = data[i] / n;
    }

    return ASIG_OK;
}

asig_status asig_fft_inverse(asig_sample *data, asig_sample *outdata, int n, asig_sample **twiddle)
{
    if (!valid_buffers(data, outdata, n, twiddle))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int i, j, k, i5, i6, i7, i8, i0, id, i1, i2, i3, i4, n2, n4, n8, n1;
    int pas, pos;
    asig_sample t1, t2, t3, t4, t5, ss1, ss3, cc1, cc3, sqrt2;

    sqrt2 = (asig_sample)1.4142135623730951; /* sqrt(2.0) */

    n1 = n - 1;
    n2 = n << 1;

    for (k = n; k > 2; k >>= 1)
    {
        id = n2;
        n2 >>= 1;
        n4 = n2 >> 2;
        n8 = n2 >> 3;
        pas = n / n2;
        i1 = 0;

        do
        {
            for (; i1 < n; i1 += id)
            {
                i2 = i1 + n4;
                i3 = i2 + n4;
                i4 = i3 + n4;
                t1 = data[i1] - data[i3];
                data[i1] += data[i3];
                data[i2] *= 2;
                data[i3] = t1 - 2 * data[i4];
                data[i4] = t1 + 2 * data[i4];

                if (n4 != 1)
                {
                    i0 = i1 + n8;
                    i2 += n8;
                    i3 += n8;
                    i4 += n8;
                    t1 = (data[i2] - data[i0]) / sqrt2;
                    t2 = (data[i4] + data[i3]) / sqrt2;
                    data[i0] += data[i2];
                    data[i2] = data[i4] - data[i3];
                    data[i3] = 2 * (-t2 - t1);
                    data[i4] = 2 * (-t2 + t1);
                }
            }

            id <<= 1;
            i1 = id - n2;
            id <<= 1;
        }
        while ( i1 < n1 );

        for (j = 2; j <= n8; j++)
        {
            pos = (j - 1) * pas;
            cc1 = twiddle[0][pos];
            ss1 = twiddle[1][pos];
            cc3 = twiddle[2][pos];
            ss3 = twiddle[3][pos];
            i = 0;
            id = n2 << 1;

            do
            {
                for (; i < n; i += id)
                {
                    i1 = i + j - 1;
                    i2 = i1 + n4;
                    i3 = i2 + n4;
                    i4 = i3 + n4;
                    i5 = i + n4 - j + 1;
                    i6 = i5 + n4;
                    i7 = i6 + n4;
                    i8 = i7 + n4;
                    t1 = data[i1] - data[i6];
                    data[i1] += data[i6];
                    t2 = data[i5] - data[i2];
                    data[i5] += data[i2];
                    t3 = data[i8] + data[i3];
                    data[i6] = data[i8] - data[i3];
                    t4 = data[i4] + data[i7];
                    data[i2] = data[i4] - data[i7];
                    t5 = t1 - t4;
                    t1 += t4;
                    t4 = t2 - t3;
                    t2 += t3;
                    data[i3] = t5 * cc1 + t4 * ss1;
                    data[i7] = -t4 * cc1 + t5 * ss1;
                    data[i4] = t1 * cc3 - t2 * ss3;
                    data[i8] = t2 * cc3 + t1 * ss3;
                }

                id <<= 1;
                i = id - n2;
                id <<= 1;
            }
            while(i < n1);
        }
    }

    /*----------------------*/
    i0 = 0;
    id = 4;

    do
    {
        for (; i0 < n1; i0 += id)
        {
            i1 = i0 + 1;
            t1 = data[i0];
            data[i0] = t1 + data[i1];
            data[i1] = t1 - data[i1];
        }

        id <<= 1;
        i0 = id - 2;
        id <<= 1;
    }
    while ( i0 < n1 );

    /* data shuffling */
    for (i = 0, j = 0, n2 = n / 2; i < n1 ; i++)
    {
        if (i < j)
        {
            t1 = data[j];
            data[j] = data[i];
            data[i] = t1;
        }

        k = n2;

        while (k <= j)
        {
            j -= k;
            k >>= 1;
        }

        j += k;
    }

    for (i = 0; i < n; i++)
    {
        outdata[i] = data[i];
    }

    return ASIG_OK;
}

