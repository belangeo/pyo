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

#include "lfo.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Mathematical pi at double precision for waveform arguments. */
#define LFO_PI 3.14159265358979323846

/* Full-cycle angle at double precision. */
#define LFO_TWO_PI (2 * LFO_PI)

/* Sample-precision waveform operations. */
#ifdef ASIG_USE_DOUBLE
#define LFO_TANH tanh
#define LFO_TAN tan
#define LFO_SIN sin
#define LFO_ATAN atan
#define LFO_FABS fabs
#define LFO_FLOOR floor
#define LFO_FMOD fmod
#define LFO_POW pow
#define LFO_COS cos
#else
#define LFO_TANH tanhf
#define LFO_TAN tanf
#define LFO_SIN sinf
#define LFO_ATAN atanf
#define LFO_FABS fabsf
#define LFO_FLOOR floorf
#define LFO_FMOD fmodf
#define LFO_POW powf
#define LFO_COS cosf
#endif // ASIG_USE_DOUBLE

/* Convert harmonic and transition sample counts without nonfinite or overflowing integer casts. */
static int bounded_count(double value)
{
    if (!(value > 0))
    {
        return 0;
    }

    if (value >= INT_MAX)
    {
        return INT_MAX;
    }

    return (int)value;
}

static void lfo_generate_ii(asig_lfo *self)
{
    asig_sample val, inc, freq, sharp, pointer, numh;
    asig_sample v1, v2, inc2, fade;
    asig_sample sharp2 = 0.0;
    int i, max_harms;

    freq = self->freq;

    if (freq < 0.00001)
    {
        freq = 0.00001;
    }
    else if (freq > self->sr_over_four)
    {
        freq = self->sr_over_four;
    }

    sharp = self->sharp;

    if (sharp < 0.0)
    {
        sharp = 0.0;
    }
    else if (sharp > 1.0)
    {
        sharp = 1.0;
    }

    inc = freq * self->one_over_sr;

    switch (self->wavetype)
    {
        case 0: /* Saw up */
            max_harms = bounded_count(self->sr_over_four / freq);
            numh = sharp * 46.0 + 4.0;

            if (numh > max_harms)
            {
                numh = max_harms;
            }

            for (i = 0; i < self->base.bufsize; i++)
            {
                pointer = self->pointer_pos + 0.5;

                if (pointer >= 1.0)
                {
                    pointer -= 1.0;
                }

                pointer = pointer * 2.0 - 1.0;
                val = pointer - LFO_TANH(numh * pointer) / LFO_TANH(numh);
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 1: /* Saw down */
            max_harms = bounded_count(self->sr_over_four / freq);
            numh = sharp * 46.0 + 4.0;

            if (numh > max_harms)
            {
                numh = max_harms;
            }

            for (i = 0; i < self->base.bufsize; i++)
            {
                pointer = self->pointer_pos + 0.5;

                if (pointer >= 1.0)
                {
                    pointer -= 1.0;
                }

                pointer = pointer * 2.0 - 1.0;
                val = -(pointer - LFO_TANH(numh * pointer) / LFO_TANH(numh));
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 2: /* Square */
            max_harms = bounded_count(self->sr_over_eight / freq);
            numh = sharp * 46.0 + 4.0;

            if (numh > max_harms)
            {
                numh = max_harms;
            }

            for (i = 0; i < self->base.bufsize; i++)
            {
                val = LFO_ATAN(numh * LFO_SIN(LFO_TWO_PI * self->pointer_pos));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 3: /* Triangle */
            max_harms = bounded_count(self->sr_over_four / freq);

            if ((sharp * 36.0) > max_harms)
            {
                numh = (asig_sample)(max_harms / 36.0);
            }
            else
            {
                numh = sharp;
            }

            for (i = 0; i < self->base.bufsize; i++)
            {
                v1 = LFO_TAN(LFO_SIN(LFO_TWO_PI * self->pointer_pos)) * self->one_over_pi_over_two;
                pointer = self->pointer_pos + 0.25;

                if (pointer > 1.0)
                {
                    pointer -= 1.0;
                }

                v2 = 4.0 * (0.5 - LFO_FABS(pointer - (asig_sample)0.5)) - 1.0;
                val = v1 * (1 - numh) + v2 * numh;
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 4: /* Pulse */
            max_harms = bounded_count(self->sr_over_eight / freq);
            numh = LFO_FLOOR(sharp * 46.0 + 4.0);

            if (numh > max_harms)
            {
                numh = max_harms;
            }

            if (LFO_FMOD(numh, 2.0) == 0.0)
            {
                numh += 1.0;
            }

            for (i = 0; i < self->base.bufsize; i++)
            {
                val = LFO_TAN(LFO_POW(LFO_FABS(LFO_SIN(LFO_TWO_PI * self->pointer_pos)), numh));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 5: /* Bi-Pulse */
            max_harms = bounded_count(self->sr_over_eight / freq);
            numh = LFO_FLOOR(sharp * 46.0 + 4.0);

            if (numh > max_harms)
            {
                numh = max_harms;
            }

            if (LFO_FMOD(numh, 2.0) == 0.0)
            {
                numh += 1.0;
            }

            for (i = 0; i < self->base.bufsize; i++)
            {
                val = LFO_TAN(LFO_POW(LFO_SIN(LFO_TWO_PI * self->pointer_pos), numh));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 6: /* SAH */
            numh = 1.0 - sharp;
            inc2 = 1.0 / bounded_count(1.0 / inc * numh);

            for (i = 0; i < self->base.bufsize; i++)
            {
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                    self->sah_pointer_pos = 0.0;
                    self->sah_last_value = self->sah_current_value;
                    self->sah_current_value = asig_random_uniform(self->random_state) * 2.0 - 1.0;
                }

                if (self->sah_pointer_pos < 1.0)
                {
                    fade = 0.5 * LFO_SIN(LFO_PI * (self->sah_pointer_pos + 0.5)) + 0.5;
                    val = self->sah_current_value * (1.0 - fade) + self->sah_last_value * fade;
                    self->sah_pointer_pos += inc2;
                }
                else
                {
                    val = self->sah_current_value;
                }

                self->base.data[i] = val;
            }

            break;

        case 7: /* Sine-mod */
            inc2 = inc * sharp * 0.99;
            sharp2 = sharp * 0.5;

            for (i = 0; i < self->base.bufsize; i++)
            {
                self->mod_pointer_pos += inc2;

                if (self->mod_pointer_pos < 0)
                {
                    self->mod_pointer_pos += 1.0;
                }
                else if (self->mod_pointer_pos >= 1)
                {
                    self->mod_pointer_pos -= 1.0;
                }

                val = ((sharp2 * LFO_COS(LFO_TWO_PI * self->mod_pointer_pos) + sharp2) +
                    (1.0 - sharp)) * LFO_SIN(LFO_TWO_PI * self->pointer_pos);
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        default:
            break;
    }
}

static void lfo_generate_ai(asig_lfo *self)
{
    asig_sample val, inc, freq, sharp, pointer, numh;
    asig_sample v1, v2, inc2, fade;
    asig_sample sharp2 = 0.0;
    int i, max_harms;

    const asig_sample *fr = self->freq_stream->data;
    sharp = self->sharp;

    if (sharp < 0.0)
    {
        sharp = 0.0;
    }
    else if (sharp > 1.0)
    {
        sharp = 1.0;
    }

    switch (self->wavetype)
    {
        case 0: /* Saw up */
            for (i = 0; i < self->base.bufsize; i++)
            {
                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_four / freq);
                numh = sharp * 46.0 + 4.0;

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                pointer = self->pointer_pos + 0.5;

                if (pointer >= 1.0)
                {
                    pointer -= 1.0;
                }

                pointer = pointer * 2.0 - 1.0;
                val = pointer - LFO_TANH(numh * pointer) / LFO_TANH(numh);
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 1: /* Saw down */
            for (i = 0; i < self->base.bufsize; i++)
            {
                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_four / freq);
                numh = sharp * 46.0 + 4.0;

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                pointer = self->pointer_pos + 0.5;

                if (pointer >= 1.0)
                {
                    pointer -= 1.0;
                }

                pointer = pointer * 2.0 - 1.0;
                val = -(pointer - LFO_TANH(numh * pointer) / LFO_TANH(numh));
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 2: /* Square */
            for (i = 0; i < self->base.bufsize; i++)
            {
                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_eight / freq);
                numh = sharp * 46.0 + 4.0;

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                val = LFO_ATAN(numh * LFO_SIN(LFO_TWO_PI * self->pointer_pos));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 3: /* Triangle */
            for (i = 0; i < self->base.bufsize; i++)
            {
                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_four / freq);

                if ((sharp * 36.0) > max_harms)
                {
                    numh = (asig_sample)(max_harms / 36.0);
                }
                else
                {
                    numh = sharp;
                }

                v1 = LFO_TAN(LFO_SIN(LFO_TWO_PI * self->pointer_pos)) * self->one_over_pi_over_two;
                pointer = self->pointer_pos + 0.25;

                if (pointer > 1.0)
                {
                    pointer -= 1.0;
                }

                v2 = 4.0 * (0.5 - LFO_FABS(pointer - (asig_sample)0.5)) - 1.0;
                val = v1 * (1 - numh) + v2 * numh;
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 4: /* Pulse */
            for (i = 0; i < self->base.bufsize; i++)
            {
                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_eight / freq);
                numh = LFO_FLOOR(sharp * 46.0 + 4.0);

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                if (LFO_FMOD(numh, 2.0) == 0.0)
                {
                    numh += 1.0;
                }

                val = LFO_TAN(LFO_POW(LFO_FABS(LFO_SIN(LFO_TWO_PI * self->pointer_pos)), numh));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 5: /* Bi-Pulse */
            for (i = 0; i < self->base.bufsize; i++)
            {
                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_eight / freq);
                numh = LFO_FLOOR(sharp * 46.0 + 4.0);

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                if (LFO_FMOD(numh, 2.0) == 0.0)
                {
                    numh += 1.0;
                }

                val = LFO_TAN(LFO_POW(LFO_SIN(LFO_TWO_PI * self->pointer_pos), numh));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 6: /* SAH */
            numh = 1.0 - sharp;

            for (i = 0; i < self->base.bufsize; i++)
            {
                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                inc2 = 1.0 / bounded_count(1.0 / inc * numh);
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                    self->sah_pointer_pos = 0.0;
                    self->sah_last_value = self->sah_current_value;
                    self->sah_current_value = asig_random_uniform(self->random_state) * 2.0 - 1.0;
                }

                if (self->sah_pointer_pos < 1.0)
                {
                    fade = 0.5 * LFO_SIN(LFO_PI * (self->sah_pointer_pos + 0.5)) + 0.5;
                    val = self->sah_current_value * (1.0 - fade) + self->sah_last_value * fade;
                    self->sah_pointer_pos += inc2;
                }
                else
                {
                    val = self->sah_current_value;
                }

                self->base.data[i] = val;
            }

            break;

        case 7: /* Sine-mod */
            sharp2 = sharp * 0.5;

            for (i = 0; i < self->base.bufsize; i++)
            {
                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                inc2 = inc * sharp * 0.99;
                self->mod_pointer_pos += inc2;

                if (self->mod_pointer_pos < 0)
                {
                    self->mod_pointer_pos += 1.0;
                }
                else if (self->mod_pointer_pos >= 1)
                {
                    self->mod_pointer_pos -= 1.0;
                }

                val = ((sharp2 * LFO_COS(LFO_TWO_PI * self->mod_pointer_pos) + sharp2) +
                    (1.0 - sharp)) * LFO_SIN(LFO_TWO_PI * self->pointer_pos);
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        default:
            break;
    }
}

static void lfo_generate_ia(asig_lfo *self)
{
    asig_sample val, inc, freq, sharp, pointer, numh;
    asig_sample v1, v2, inc2, fade;
    asig_sample sharp2 = 0.0;
    int i, max_harms;

    freq = self->freq;

    if (freq < 0.00001)
    {
        freq = 0.00001;
    }
    else if (freq > self->sr_over_four)
    {
        freq = self->sr_over_four;
    }

    inc = freq * self->one_over_sr;

    const asig_sample *sh = self->sharp_stream->data;

    switch (self->wavetype)
    {
        case 0: /* Saw up */
            max_harms = bounded_count(self->sr_over_four / freq);

            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                numh = sharp * 46.0 + 4.0;

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                pointer = self->pointer_pos + 0.5;

                if (pointer >= 1.0)
                {
                    pointer -= 1.0;
                }

                pointer = pointer * 2.0 - 1.0;
                val = pointer - LFO_TANH(numh * pointer) / LFO_TANH(numh);
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 1: /* Saw down */
            max_harms = bounded_count(self->sr_over_four / freq);

            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                numh = sharp * 46.0 + 4.0;

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                pointer = self->pointer_pos + 0.5;

                if (pointer >= 1.0)
                {
                    pointer -= 1.0;
                }

                pointer = pointer * 2.0 - 1.0;
                val = -(pointer - LFO_TANH(numh * pointer) / LFO_TANH(numh));
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 2: /* Square */
            max_harms = bounded_count(self->sr_over_eight / freq);

            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                numh = sharp * 46.0 + 4.0;

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                val = LFO_ATAN(numh * LFO_SIN(LFO_TWO_PI * self->pointer_pos));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 3: /* Triangle */
            max_harms = bounded_count(self->sr_over_four / freq);

            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                if ((sharp * 36.0) > max_harms)
                {
                    numh = (asig_sample)(max_harms / 36.0);
                }
                else
                {
                    numh = sharp;
                }

                v1 = LFO_TAN(LFO_SIN(LFO_TWO_PI * self->pointer_pos)) * self->one_over_pi_over_two;
                pointer = self->pointer_pos + 0.25;

                if (pointer > 1.0)
                {
                    pointer -= 1.0;
                }

                v2 = 4.0 * (0.5 - LFO_FABS(pointer - (asig_sample)0.5)) - 1.0;
                val = v1 * (1 - numh) + v2 * numh;
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 4: /* Pulse */
            max_harms = bounded_count(self->sr_over_eight / freq);

            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                numh = LFO_FLOOR(sharp * 46.0 + 4.0);

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                if (LFO_FMOD(numh, 2.0) == 0.0)
                {
                    numh += 1.0;
                }

                val = LFO_TAN(LFO_POW(LFO_FABS(LFO_SIN(LFO_TWO_PI * self->pointer_pos)), numh));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 5: /* Bi-Pulse */
            max_harms = bounded_count(self->sr_over_eight / freq);

            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                numh = LFO_FLOOR(sharp * 46.0 + 4.0);

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                if (LFO_FMOD(numh, 2.0) == 0.0)
                {
                    numh += 1.0;
                }

                val = LFO_TAN(LFO_POW(LFO_SIN(LFO_TWO_PI * self->pointer_pos), numh));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 6: /* SAH */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                numh = 1.0 - sharp;
                inc2 = 1.0 / bounded_count(1.0 / inc * numh);
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                    self->sah_pointer_pos = 0.0;
                    self->sah_last_value = self->sah_current_value;
                    self->sah_current_value = asig_random_uniform(self->random_state) * 2.0 - 1.0;
                }

                if (self->sah_pointer_pos < 1.0)
                {
                    fade = 0.5 * LFO_SIN(LFO_PI * (self->sah_pointer_pos + 0.5)) + 0.5;
                    val = self->sah_current_value * (1.0 - fade) + self->sah_last_value * fade;
                    self->sah_pointer_pos += inc2;
                }
                else
                {
                    val = self->sah_current_value;
                }

                self->base.data[i] = val;
            }

            break;

        case 7: /* Sine-mod */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                inc2 = inc * sharp * 0.99;
                sharp2 = sharp * 0.5;
                self->mod_pointer_pos += inc2;

                if (self->mod_pointer_pos < 0)
                {
                    self->mod_pointer_pos += 1.0;
                }
                else if (self->mod_pointer_pos >= 1)
                {
                    self->mod_pointer_pos -= 1.0;
                }

                val = ((sharp2 * LFO_COS(LFO_TWO_PI * self->mod_pointer_pos) + sharp2) +
                    (1.0 - sharp)) * LFO_SIN(LFO_TWO_PI * self->pointer_pos);
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        default:
            break;
    }
}

static void lfo_generate_aa(asig_lfo *self)
{
    asig_sample val, inc, freq, sharp, pointer, numh;
    asig_sample v1, v2, inc2, fade;
    asig_sample sharp2 = 0.0;
    int i, max_harms;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *sh = self->sharp_stream->data;

    switch (self->wavetype)
    {
        case 0: /* Saw up */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_four / freq);
                numh = sharp * 46.0 + 4.0;

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                pointer = self->pointer_pos + 0.5;

                if (pointer >= 1.0)
                {
                    pointer -= 1.0;
                }

                pointer = pointer * 2.0 - 1.0;
                val = pointer - LFO_TANH(numh * pointer) / LFO_TANH(numh);
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 1: /* Saw down */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_four / freq);
                numh = sharp * 46.0 + 4.0;

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                pointer = self->pointer_pos + 0.5;

                if (pointer >= 1.0)
                {
                    pointer -= 1.0;
                }

                pointer = pointer * 2.0 - 1.0;
                val = -(pointer - LFO_TANH(numh * pointer) / LFO_TANH(numh));
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 2: /* Square */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_eight / freq);
                numh = sharp * 46.0 + 4.0;

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                val = LFO_ATAN(numh * LFO_SIN(LFO_TWO_PI * self->pointer_pos));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 3: /* Triangle */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_four / freq);

                if ((sharp * 36.0) > max_harms)
                {
                    numh = (asig_sample)(max_harms / 36.0);
                }
                else
                {
                    numh = sharp;
                }

                v1 = LFO_TAN(LFO_SIN(LFO_TWO_PI * self->pointer_pos)) * self->one_over_pi_over_two;
                pointer = self->pointer_pos + 0.25;

                if (pointer > 1.0)
                {
                    pointer -= 1.0;
                }

                v2 = 4.0 * (0.5 - LFO_FABS(pointer - (asig_sample)0.5)) - 1.0;
                val = v1 * (1 - numh) + v2 * numh;
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 4: /* Pulse */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_eight / freq);
                numh = LFO_FLOOR(sharp * 46.0 + 4.0);

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                if (LFO_FMOD(numh, 2.0) == 0.0)
                {
                    numh += 1.0;
                }

                val = LFO_TAN(LFO_POW(LFO_FABS(LFO_SIN(LFO_TWO_PI * self->pointer_pos)), numh));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 5: /* Bi-Pulse */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                max_harms = bounded_count(self->sr_over_eight / freq);
                numh = LFO_FLOOR(sharp * 46.0 + 4.0);

                if (numh > max_harms)
                {
                    numh = max_harms;
                }

                if (LFO_FMOD(numh, 2.0) == 0.0)
                {
                    numh += 1.0;
                }

                val = LFO_TAN(LFO_POW(LFO_SIN(LFO_TWO_PI * self->pointer_pos), numh));
                self->base.data[i] = val * self->one_over_pi_over_two;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        case 6: /* SAH */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                numh = 1.0 - sharp;
                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                inc2 = 1.0 / bounded_count(1.0 / inc * numh);
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                    self->sah_pointer_pos = 0.0;
                    self->sah_last_value = self->sah_current_value;
                    self->sah_current_value = asig_random_uniform(self->random_state) * 2.0 - 1.0;
                }

                if (self->sah_pointer_pos < 1.0)
                {
                    fade = 0.5 * LFO_SIN(LFO_PI * (self->sah_pointer_pos + 0.5)) + 0.5;
                    val = self->sah_current_value * (1.0 - fade) + self->sah_last_value * fade;
                    self->sah_pointer_pos += inc2;
                }
                else
                {
                    val = self->sah_current_value;
                }

                self->base.data[i] = val;
            }

            break;

        case 7: /* Sine-mod */
            for (i = 0; i < self->base.bufsize; i++)
            {
                sharp = sh[i];

                if (sharp < 0.0)
                {
                    sharp = 0.0;
                }
                else if (sharp > 1.0)
                {
                    sharp = 1.0;
                }

                freq = fr[i];

                if (freq < 0.00001)
                {
                    freq = 0.00001;
                }
                else if (freq > self->sr_over_four)
                {
                    freq = self->sr_over_four;
                }

                inc = freq * self->one_over_sr;
                inc2 = inc * sharp * 0.99;
                sharp2 = sharp * 0.5;
                self->mod_pointer_pos += inc2;

                if (self->mod_pointer_pos < 0)
                {
                    self->mod_pointer_pos += 1.0;
                }
                else if (self->mod_pointer_pos >= 1)
                {
                    self->mod_pointer_pos -= 1.0;
                }

                val = ((sharp2 * LFO_COS(LFO_TWO_PI * self->mod_pointer_pos) + sharp2) +
                    (1.0 - sharp)) * LFO_SIN(LFO_TWO_PI * self->pointer_pos);
                self->base.data[i] = val;
                self->pointer_pos += inc;

                if (self->pointer_pos < 0)
                {
                    self->pointer_pos += 1.0;
                }
                else if (self->pointer_pos >= 1)
                {
                    self->pointer_pos -= 1.0;
                }

            }

            break;

        default:
            break;
    }
}

static void select_mode(asig_lfo *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->sharp_stream != NULL) * 10;

    switch (procmode)
    {
        case 0:
            self->process = lfo_generate_ii;
            break;

        case 1:
            self->process = lfo_generate_ai;
            break;

        case 10:
            self->process = lfo_generate_ia;
            break;

        case 11:
            self->process = lfo_generate_aa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_lfo_process(object);
}

asig_status asig_lfo_init(
    asig_lfo *self,
    double sample_rate,
    int frames,
    int waveform,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (waveform < 0 || waveform > 7)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    asig_sample converted_rate = (asig_sample)sample_rate;
    self->one_over_sr = 1.0 / converted_rate;
    if (!isfinite(converted_rate) || converted_rate <= 0 || !isfinite(self->one_over_sr) || self->one_over_sr <= 0)
    {
        asig_lfo_destroy(self);

        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = 100;
    self->sharp = .5;
    self->wavetype = waveform;
    self->one_over_pi_over_two = 1.0 / (LFO_PI / 2.0);
    self->sr_over_four = converted_rate * .25;
    self->sr_over_eight = converted_rate * .125;
    select_mode(self);
    asig_lfo_set_random_state(self, random_state);

    return ASIG_OK;
}

asig_status asig_lfo_init_from_server(
    asig_lfo *self,
    const asig_server *server,
    int waveform,
    uint32_t *random_state,
    const asig_allocator *allocator
)
{
    return asig_lfo_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        waveform,
        random_state,
        allocator
    );
}

void asig_lfo_process(asig_lfo *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

void asig_lfo_destroy(asig_lfo *self)
{
    if (!self)
    {
        return;
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_lfo_reset(asig_lfo *self)
{
    self->pointer_pos = self->sah_pointer_pos = self->mod_pointer_pos = 0;
}

asig_status asig_lfo_set_type(asig_lfo *self, int waveform)
{
    if (!self || !self->base.data || waveform < 0 || waveform > 7)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->wavetype = waveform;

    return ASIG_OK;
}

asig_status asig_lfo_set_random_state(asig_lfo *self, uint32_t *random_state)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->random_state = random_state;
    self->sah_current_value = self->sah_last_value = random_state ?
        asig_random_uniform(random_state) * 2.0 - 1.0 : 0;

    return ASIG_OK;
}

asig_status asig_lfo_set_freq(asig_lfo *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    select_mode(self);

    return ASIG_OK;
}

asig_status asig_lfo_set_sharp(asig_lfo *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->sharp = value;
    self->sharp_stream = source;
    select_mode(self);

    return ASIG_OK;
}

