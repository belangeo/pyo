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

#include "window.h"

#include <limits.h>
#include <math.h>

/* Match the selected sample precision in trigonometric preparation. */
#ifdef ASIG_USE_DOUBLE
#define WINDOW_COS cos
#define WINDOW_SIN sin
#else
#define WINDOW_COS cosf
#define WINDOW_SIN sinf
#endif // ASIG_USE_DOUBLE

asig_status asig_window_generate(asig_sample *window, size_t count, asig_window_type wintype)
{
    if (!window || count == 0 || count > INT_MAX / 2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (count == 1)
    {
        window[0] = 1;
        return ASIG_OK;
    }

    size_t size = count;
    size_t i;
    asig_sample arg;

    switch (wintype)
    {
        case ASIG_WINDOW_RECTANGULAR:

            /* Rectangular */
            for (i = 0; i < size; i++)
            {
                window[i] = (asig_sample)(1.0);
            }

            break;

        case ASIG_WINDOW_HAMMING:
            /* Hamming */
            arg = (asig_sample)(2.0 * 3.14159265358979323846 / (size - 1));

            for (i = 0; i < size; i++)
            {
                window[i] = (asig_sample)(0.54 - 0.46 * WINDOW_COS(arg * i));
            }

            break;

        case ASIG_WINDOW_HANN:
            /* Hanning */
            arg = (asig_sample)(2.0 * 3.14159265358979323846 / (size - 1));

            for (i = 0; i < size; i++)
            {
                window[i] = (asig_sample)(0.5 - 0.5 * WINDOW_COS(arg * i));
            }

            break;

        case ASIG_WINDOW_BARTLETT:
            /* Bartlett (triangle) */
            arg = (asig_sample)(2.0 / (size - 1));

            for (i = 0; i < (size - 1) / 2; i++)
            {
                window[i] = (asig_sample)(i * arg);
            }

            for ( ; i < size; i++)
            {
                window[i] = (asig_sample)(2.0 - i * arg);
            }

            break;

        case ASIG_WINDOW_BLACKMAN:
            /* Blackman (3 term) */
            arg = (asig_sample)(2.0 * 3.14159265358979323846 / (size - 1));

            for (i = 0; i < size; i++)
            {
                window[i] = (asig_sample)(0.42323 - 0.49755 * WINDOW_COS(arg * i) + 0.07922 * WINDOW_COS(2 * arg * i));
            }

            break;

        case ASIG_WINDOW_BLACKMAN_HARRIS_4:
            /* Blackman-Harris (4 term) */
            arg = (asig_sample)(2.0 * 3.14159265358979323846 / (size - 1));

            for (i = 0; i < size; i++)
            {
                window[i] = (asig_sample)(0.35875 - 0.48829 * WINDOW_COS(arg * i) + 0.14128 * WINDOW_COS(2 * arg * i) -
                            0.01168 * WINDOW_COS(3 * arg * i));
            }

            break;

        case ASIG_WINDOW_BLACKMAN_HARRIS_7:
            /* Blackman-Harris (7 term) */
            arg = (asig_sample)(2.0 * 3.14159265358979323846 / (size - 1));

            for (i = 0; i < size; i++)
            {
                window[i] = (asig_sample)(0.2712203606 - 0.4334446123 * WINDOW_COS(arg * i) +
                            0.21800412 * WINDOW_COS(2 * arg * i) - 0.0657853433 * WINDOW_COS(3 * arg * i) +
                            0.0107618673 * WINDOW_COS(4 * arg * i) - 0.0007700127 * WINDOW_COS(5 * arg * i) +
                            0.00001368088 * WINDOW_COS(6 * arg * i));
            }

            break;

        case ASIG_WINDOW_TUKEY:
            /* Tuckey (alpha = 0.66) */
            arg = (asig_sample)(0.66);

            for (i = 0; i < (size_t)(arg * size / 2); i++)
            {
                window[i] = (asig_sample)(0.5 * (1 + WINDOW_COS(
                    (asig_sample)(3.14159265358979323846 * (2 * i / (arg * size) - 1))
                )));
            }

            for ( ; i < (size_t)(size * (1 - arg / 2)); i++)
            {
                window[i] = (asig_sample)(1.0);
            }

            for ( ; i < size; i++)
            {
                window[i] = (asig_sample)(0.5 * (1 + WINDOW_COS(
                    (asig_sample)(3.14159265358979323846 * (2 * i / (arg * size) - 2 / arg + 1))
                )));
            }

            break;

        case ASIG_WINDOW_SINE:
            /* Sine */
            arg = (asig_sample)(3.14159265358979323846 / (size - 1));

            for (i = 0; i < size; i++)
            {
                window[i] = (asig_sample)(WINDOW_SIN(arg * i));
            }

            break;

        default:
            /* default is hanning */
            arg = (asig_sample)(2.0 * 3.14159265358979323846 / (size - 1));

            for (i = 0; i < size; i++)
            {
                window[i] = (asig_sample)(0.5 - 0.5 * WINDOW_COS(arg * i));
            }

            break;
    }

    return ASIG_OK;
}
