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

#include "arithmetic.h"

static void process_ii(asig_sample *data, int frames, asig_param mul, asig_param add)
{
    asig_sample m, a, old, val;
    int i;
    m = mul.scalar;
    a = add.scalar;
    if (m != 1 || a != 0)
    {
        for (i=0; i<frames; i++)
        {
            old = data[i];
            val = m * old + a;
            data[i] = val;
        }
    }
}

static void process_ai(asig_sample *data, int frames, asig_param mul, asig_param add)
{
    asig_sample a, old, val;
    int i;
    const asig_sample *m = mul.audio;
    a = add.scalar;
    for (i=0; i<frames; i++)
    {
        old = data[i];
        val = m[i] * old + a;
        data[i] = val;
    }
}

static void process_ia(asig_sample *data, int frames, asig_param mul, asig_param add)
{
    asig_sample m, old, val;
    int i;
    m = mul.scalar;
    const asig_sample *a = add.audio;
    for (i=0; i<frames; i++)
    {
        old = data[i];
        val = m * old + a[i];
        data[i] = val;
    }
}

static void process_aa(asig_sample *data, int frames, asig_param mul, asig_param add)
{
    asig_sample old, val;
    int i;
    const asig_sample *m = mul.audio;
    const asig_sample *a = add.audio;
    for (i=0; i<frames; i++)
    {
        old = data[i];
        val = m[i] * old + a[i];
        data[i] = val;
    }
}

static void process_revai(asig_sample *data, int frames, asig_param mul, asig_param add)
{
    asig_sample tmp, a, old, val;
    int i;
    const asig_sample *m = mul.audio;
    a = add.scalar;
    for (i=0; i<frames; i++)
    {
        old = data[i];
        tmp = m[i];
        if (tmp < 0.00001 && tmp > -0.00001)
        {
            tmp = (asig_sample)0.00001;
        }

        val = old / tmp + a;
        data[i] = val;
    }
}

static void process_revaa(asig_sample *data, int frames, asig_param mul, asig_param add)
{
    asig_sample tmp, old, val;
    int i;
    const asig_sample *m = mul.audio;
    const asig_sample *a = add.audio;
    for (i=0; i<frames; i++)
    {
        old = data[i];
        tmp = m[i];
        if (tmp < 0.00001 && tmp > -0.00001)
        {
            tmp = (asig_sample)0.00001;
        }

        val = old / tmp + a[i];
        data[i] = val;
    }
}

static void process_ireva(asig_sample *data, int frames, asig_param mul, asig_param add)
{
    asig_sample m, old, val;
    int i;
    m = mul.scalar;
    const asig_sample *a = add.audio;
    for (i=0; i<frames; i++)
    {
        old = data[i];
        val = m * old - a[i];
        data[i] = val;
    }
}

static void process_areva(asig_sample *data, int frames, asig_param mul, asig_param add)
{
    asig_sample old, val;
    int i;
    const asig_sample *m = mul.audio;
    const asig_sample *a = add.audio;
    for (i=0; i<frames; i++)
    {
        old = data[i];
        val = m[i] * old - a[i];
        data[i] = val;
    }
}

static void process_revareva(asig_sample *data, int frames, asig_param mul, asig_param add)
{
    asig_sample tmp, old, val;
    int i;
    const asig_sample *m = mul.audio;
    const asig_sample *a = add.audio;
    for (i=0; i<frames; i++)
    {
        old = data[i];
        tmp = m[i];
        if (tmp < 0.00001 && tmp > -0.00001)
        {
            tmp = (asig_sample)0.00001;
        }

        val = old / tmp - a[i];
        data[i] = val;
    }
}

asig_postprocess_fn asig_postprocess_select(int mul_mode, int add_mode)
{
    static const asig_postprocess_fn kernels[3][3] = {
        {process_ii, process_ia, process_ireva},
        {process_ai, process_aa, process_areva},
        {process_revai, process_revaa, process_revareva}
    };
    if (mul_mode < 0 || mul_mode > 2 || add_mode < 0 || add_mode > 2)
        return NULL;
    return kernels[mul_mode][add_mode];
}
