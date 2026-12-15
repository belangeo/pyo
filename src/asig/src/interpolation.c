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

#include "interpolation.h"

#include <math.h>

/* Precision-specific cosine used by table interpolation. */
#ifdef ASIG_USE_DOUBLE
#define INTERP_COS cos
#else
#define INTERP_COS cosf
#endif // ASIG_USE_DOUBLE

asig_sample asig_interpolate_nointerp(const asig_sample *buf, size_t index, asig_sample frac, size_t size)
{
    if (!buf || size == 0 || index > size)
    {
        return 0;
    }

    (void)frac;
    (void)size;
    return buf[index];
}

asig_sample asig_interpolate_linear(const asig_sample *buf, size_t index, asig_sample frac, size_t size)
{
    if (!buf || size == 0 || index > size)
    {
        return 0;
    }

    if (index == size)
    {
        return buf[size];
    }

    (void)size;
    asig_sample x1 = buf[index];
    asig_sample x2 = buf[index + 1];
    return (x1 + (x2 - x1) * frac);
}

asig_sample asig_interpolate_cosine(const asig_sample *buf, size_t index, asig_sample frac, size_t size)
{
    if (!buf || size == 0 || index > size)
    {
        return 0;
    }

    if (index == size)
    {
        return buf[size];
    }

    (void)size;
    asig_sample frac2;
    asig_sample x1 = buf[index];
    asig_sample x2 = buf[index + 1];

    frac2 = (asig_sample)((1.0 - INTERP_COS((asig_sample)(frac * 3.141592653589793))) * 0.5);
    return (x1 + (x2 - x1) * frac2);
}

asig_sample asig_interpolate_cubic(const asig_sample *buf, size_t index, asig_sample frac, size_t size)
{
    if (!buf || size == 0 || index > size)
    {
        return 0;
    }

    if (index == size && size != 1)
    {
        return buf[size];
    }

    asig_sample x0, x3, a0, a1, a2, a3;

    if (size == 1)
    {
        return buf[0];
    }
    else if (size == 2)
    {
        return asig_interpolate_linear(buf, index, frac, size);
    }

    asig_sample x1 = buf[index];
    asig_sample x2 = buf[index + 1];

    if (index == 0)
    {
        x0 = x1 + (x1 - x2);
        x3 = buf[index + 2];
    }
    else if (index >= (size - 2))
    {
        x0 = buf[index - 1];
        x3 = x2 + (x2 - x1);
    }
    else
    {
        x0 = buf[index - 1];
        x3 = buf[index + 2];
    }

    a3 = frac * frac;
    a3 = (asig_sample)(a3 - 1.0);
    a3 = (asig_sample)(a3 * (1.0 / 6.0));
    a2 = (asig_sample)((frac + 1.0) * 0.5);
    a0 = (asig_sample)(a2 - 1.0);
    a1 = (asig_sample)(a3 * 3.0);
    a2 -= a1;
    a0 -= a3;
    a1 -= frac;
    a0 *= frac;
    a1 *= frac;
    a2 *= frac;
    a3 *= frac;
    a1 = (asig_sample)(a1 + 1.0);

    return (a0 * x0 + a1 * x1 + a2 * x2 + a3 * x3);
}

asig_interpolation_fn asig_interpolation_select(int mode)
{
    switch (mode)
    {
        case ASIG_INTERPOLATION_NONE: return asig_interpolate_nointerp;
        case ASIG_INTERPOLATION_DEFAULT:
        case ASIG_INTERPOLATION_LINEAR: return asig_interpolate_linear;
        case ASIG_INTERPOLATION_COSINE: return asig_interpolate_cosine;
        case ASIG_INTERPOLATION_CUBIC: return asig_interpolate_cubic;
        default: return NULL;
    }
}
