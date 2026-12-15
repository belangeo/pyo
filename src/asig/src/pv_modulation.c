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

#include "pv_modulation.h"
#include "pv_internal.h"

void asig_pv_modulation_fill(asig_sample *table, int shape, uint32_t *random_state)
{
    int i;

    if (shape < 0 || shape > 7)
    {
        shape = 0;
    }

    if (shape == 0)
    {
        for (i = 0; i < 8192; i++)
        {
            table[i] = (asig_sample)(PV_SIN(PV_TWO_PI * i / 8192.0) * 0.5 + 0.5);
        }
    }
    else if (shape == 1)
    {
        for (i = 0; i < 8192; i++)
        {
            table[i] = (asig_sample)(1.0 - (i / 8191.0));
        }
    }
    else if (shape == 2)
    {
        for (i = 0; i < 8192; i++)
        {
            table[i] = (asig_sample)(i / 8191.0);
        }
    }
    else if (shape == 3)
    {
        for (i = 0; i < 4096; i++)
        {
            table[i] = 1.0;
        }

        for (i = 4096; i < 8192; i++)
        {
            table[i] = 0.0;
        }
    }
    else if (shape == 4)
    {
        for (i = 0; i < 2048; i++)
        {
            table[i] = (asig_sample)(i / 4095.0) + 0.5;
        }

        for (i = 2048; i < 6144; i++)
        {
            table[i] = (asig_sample)(1.0 - ((i - 2048) / 4095.0));
        }

        for (i = 6144; i < 8192; i++)
        {
            table[i] = (asig_sample)((i - 6144) / 4095.0);
        }
    }
    else if (shape == 5)
    {
        asig_sample val = asig_random_uniform(random_state);
        table[0] = val;

        for (i = 1; i < 8192; i++)
        {
            val += asig_random_uniform(random_state) * 0.04 - 0.02;

            if (val < 0)
            {
                val = -val;
            }
            else if (val >= 1.0)
            {
                val = 1.0 - (val - 1.0);
            }

            table[i] = val;
        }
    }
    else if (shape == 6)
    {
        asig_sample val = asig_random_uniform(random_state);
        table[0] = val;

        for (i = 1; i < 8192; i++)
        {
            val += asig_random_uniform(random_state) * 0.14 - 0.07;

            if (val < 0)
            {
                val = -val;
            }
            else if (val >= 1.0)
            {
                val = 1.0 - (val - 1.0);
            }

            table[i] = val;
        }
    }
    else if (shape == 7)
    {
        for (i = 0; i < 8192; i++)
        {
            table[i] = asig_random_uniform(random_state);
        }
    }

    table[8192] = table[0];
}
