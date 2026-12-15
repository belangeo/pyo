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

#include "hrtf.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Sample-precision angular interpolation operations. */
#ifdef ASIG_USE_DOUBLE
#define HRTF_FABS fabs
#define HRTF_FLOOR floor
#define HRTF_COS cos
#define HRTF_SIN sin
#else
#define HRTF_FABS fabsf
#define HRTF_FLOOR floorf
#define HRTF_COS cosf
#define HRTF_SIN sinf
#endif // ASIG_USE_DOUBLE

static void process_callback(void *object)
{
    asig_hrtf_process(object);
}

asig_status asig_hrtf_init(
    asig_hrtf *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    const asig_hrtf_data *data,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (frames <= 0 || frames > INT_MAX / 2 || !asig_stream_is_valid(input, frames) ||
        !data || !data->storage || !asig_hrtf_data_length_is_valid(data->length))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(&self->base, sample_rate, frames, 2, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->data = data;
    self->length = data->length;
    self->storage = selected.alloc(selected.context, (size_t)self->length * 10 * sizeof(asig_sample));
    if (!self->storage)
    {
        asig_hrtf_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->storage, 0, (size_t)self->length * 10 * sizeof(asig_sample));
    self->hrtf_input_tmp = self->storage;
    for (int ear = 0; ear < 2; ear++)
    {
        self->current_impulses[ear] = self->storage + (size_t)self->length * (1 + ear);
        self->previous_impulses[ear] = self->storage + (size_t)self->length * (3 + ear);
    }

    self->scratch = self->storage + (size_t)self->length * 5;
    for (int i = 0; i < 4; i++)
    {
        self->twiddle[i] = self->storage + (size_t)self->length * 9 + i * (self->length / 8);
    }

    asig_fft_compute_twiddle(self->twiddle, self->length);

    return ASIG_OK;
}

asig_status asig_hrtf_init_from_server(
    asig_hrtf *self,
    const asig_server *server,
    const asig_stream *input,
    const asig_hrtf_data *data,
    const asig_allocator *allocator
)
{
    return asig_hrtf_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        data,
        allocator
    );
}

void asig_hrtf_process(asig_hrtf *self)
{
    int i, k, hsize = self->length / 2;
    int tmp_count, azim_index_down, azim_index_up, elev_index, elev_index_array;
    asig_sample azi, ele, norm_elev, sig, elev_frac, elev_frac_inv;
    asig_sample azim_frac_down, azim_frac_inv_down, azim_frac_up, azim_frac_inv_up, cross_coeff, cross_coeff_inv;
    asig_sample magL, angL, magR, angR;
    asig_sample *inframeL = self->scratch, *inframeR = self->scratch + self->length;
    asig_sample *realL = self->scratch + self->length * 2;
    asig_sample *imagL = realL + hsize, *realR = imagL + hsize, *imagR = realR + hsize;
    const asig_sample *hrtf_diff = self->data->hrtf_diff;
    asig_sample **const *mag_left = self->data->mag_left;
    asig_sample **const *ang_left = self->data->ang_left;
    asig_sample **const *mag_right = self->data->mag_right;
    asig_sample **const *ang_right = self->data->ang_right;

    const asig_sample *in = self->input->data;

    for (i = 0; i < self->base.bufsize; i++)
    {
        if (self->hrtf_sample_count == 0)
        {
            if ((self->azi_stream != NULL))
            {
                azi = self->azi_stream->data[i];
            }
            else
            {
                azi = self->azi;
            }

            if ((self->ele_stream != NULL))
            {
                ele = self->ele_stream->data[i];
            }
            else
            {
                ele = self->ele;
            }

            if (azi < 0.0f)
            {
                azi += 360.0f;
            }

            if (azi >= 359.9999f)
            {
                azi = 359.9999f;
            }

            if (ele < -39.9999f)
            {
                ele = -39.9999f;
            }
            else if (ele >= 89.9999f)
            {
                ele = 89.9999f;
            }

            if (!isfinite(azi))
            {
                azi = 0;
            }

            if (azi < 0)
            {
                azi = fmod(azi, 360.0) + 360.0;
                if (azi >= 359.9999f)
                {
                    azi = 359.9999f;
                }
            }

            if (!isfinite(ele))
            {
                ele = 0;
            }

            /* Removes the chirp at 360->0 degrees azimuth boundary. */
            if (HRTF_FABS(self->hrtf_last_azi - azi) > 300.0f)
            {
                self->hrtf_last_azi = azi;
            }

            self->hrtf_last_azi = azi + (self->hrtf_last_azi - azi) * 0.5;
            self->hrtf_last_ele = ele + (self->hrtf_last_ele - ele) * 0.5;

            for (k = 0; k < self->length; k++)
            {
                self->previous_impulses[0][k] = self->current_impulses[0][k];
                self->previous_impulses[1][k] = self->current_impulses[1][k];
            }

            norm_elev = self->hrtf_last_ele * 0.1f;
            elev_index = (int)HRTF_FLOOR(norm_elev);
            elev_index_array = elev_index + 4;
            elev_frac = norm_elev - elev_index;
            elev_frac_inv = 1.0f - elev_frac;

            if (norm_elev < 8.0f)   // If elevation is less than 80 degrees.
            {
                azim_index_down = (int)(self->hrtf_last_azi / hrtf_diff[elev_index_array]);
                azim_frac_down = (self->hrtf_last_azi / hrtf_diff[elev_index_array]) - azim_index_down;
                azim_frac_inv_down = 1.0f - azim_frac_down;
                azim_index_up = (int)(self->hrtf_last_azi / hrtf_diff[elev_index_array + 1]);
                azim_frac_up = (self->hrtf_last_azi / hrtf_diff[elev_index_array + 1]) - azim_index_up;
                azim_frac_inv_up = 1.0f - azim_frac_up;

                for (k = 0; k < hsize; k++)
                {
                    magL = elev_frac_inv *
                           (azim_frac_inv_down * mag_left[elev_index_array][azim_index_down][k] +
                            azim_frac_down * mag_left[elev_index_array][azim_index_down + 1][k]) +
                           elev_frac *
                           (azim_frac_inv_up * mag_left[elev_index_array + 1][azim_index_up][k] +
                            azim_frac_up * mag_left[elev_index_array + 1][azim_index_up + 1][k]);
                    angL = elev_frac_inv *
                           (azim_frac_inv_down * ang_left[elev_index_array][azim_index_down][k] +
                            azim_frac_down * ang_left[elev_index_array][azim_index_down + 1][k]) +
                           elev_frac *
                           (azim_frac_inv_up * ang_left[elev_index_array + 1][azim_index_up][k] +
                            azim_frac_up * ang_left[elev_index_array + 1][azim_index_up + 1][k]);
                    magR = elev_frac_inv *
                           (azim_frac_inv_down * mag_right[elev_index_array][azim_index_down][k] +
                            azim_frac_down * mag_right[elev_index_array][azim_index_down + 1][k]) +
                           elev_frac *
                           (azim_frac_inv_up * mag_right[elev_index_array + 1][azim_index_up][k] +
                            azim_frac_up * mag_right[elev_index_array + 1][azim_index_up + 1][k]);
                    angR = elev_frac_inv *
                           (azim_frac_inv_down * ang_right[elev_index_array][azim_index_down][k] +
                            azim_frac_down * ang_right[elev_index_array][azim_index_down + 1][k]) +
                           elev_frac *
                           (azim_frac_inv_up * ang_right[elev_index_array + 1][azim_index_up][k] +
                            azim_frac_up * ang_right[elev_index_array + 1][azim_index_up + 1][k]);
                    realL[k] = magL * HRTF_COS(angL);
                    imagL[k] = magL * HRTF_SIN(angL);
                    realR[k] = magR * HRTF_COS(angR);
                    imagR[k] = magR * HRTF_SIN(angR);
                }
            }
            else // Top elevations interpolate two lower measurements and the pole.
            {
                azim_index_down = (int)(self->hrtf_last_azi / hrtf_diff[elev_index_array]);
                azim_frac_down = (self->hrtf_last_azi / hrtf_diff[elev_index_array]) - azim_index_down;
                azim_frac_inv_down = 1.0f - azim_frac_down;

                for (k = 0; k < hsize; k++)
                {
                    magL = elev_frac_inv *
                           (azim_frac_inv_down * mag_left[elev_index_array][azim_index_down][k] +
                            azim_frac_down * mag_left[elev_index_array][azim_index_down + 1][k]) +
                           elev_frac * mag_left[13][0][k];
                    angL = elev_frac_inv *
                           (azim_frac_inv_down * ang_left[elev_index_array][azim_index_down][k] +
                            azim_frac_down * ang_left[elev_index_array][azim_index_down + 1][k]) +
                           elev_frac * ang_left[13][0][k];
                    magR = elev_frac_inv *
                           (azim_frac_inv_down * mag_right[elev_index_array][azim_index_down][k] +
                            azim_frac_down * mag_right[elev_index_array][azim_index_down + 1][k]) +
                           elev_frac * mag_right[13][0][k];
                    angR = elev_frac_inv *
                           (azim_frac_inv_down * ang_right[elev_index_array][azim_index_down][k] +
                            azim_frac_down * ang_right[elev_index_array][azim_index_down + 1][k]) +
                           elev_frac * ang_right[13][0][k];
                    realL[k] = magL * HRTF_COS(angL);
                    imagL[k] = magL * HRTF_SIN(angL);
                    realR[k] = magR * HRTF_COS(angR);
                    imagR[k] = magR * HRTF_SIN(angR);
                }
            }

            inframeL[0] = realL[0];
            inframeR[0] = realR[0];
            inframeL[hsize] = 0.0;
            inframeR[hsize] = 0.0;

            for (k = 1; k < hsize; k++)
            {
                inframeL[k] = realL[k];
                inframeL[self->length - k] = imagL[k];
                inframeR[k] = realR[k];
                inframeR[self->length - k] = imagR[k];
            }

            asig_fft_inverse(inframeL, self->current_impulses[0], self->length, self->twiddle);
            asig_fft_inverse(inframeR, self->current_impulses[1], self->length, self->twiddle);
        }

        tmp_count = self->hrtf_count;
        cross_coeff = (asig_sample)self->hrtf_sample_count / (asig_sample)self->length;
        cross_coeff_inv = 1.0 - cross_coeff;
        self->base.samples[i] = 0.0;
        self->base.samples[i + self->base.bufsize] = 0.0;

        for (k = 0; k < self->length; k++)
        {
            if (tmp_count < 0)
            {
                tmp_count += self->length;
            }

            sig = self->hrtf_input_tmp[tmp_count];
            self->base.samples[i] += sig * (cross_coeff * self->current_impulses[0][k] +
                                              cross_coeff_inv * self->previous_impulses[0][k]);
            self->base.samples[i + self->base.bufsize] += sig * (cross_coeff * self->current_impulses[1][k] +
                    cross_coeff_inv * self->previous_impulses[1][k]);
            tmp_count--;
        }

        self->hrtf_count++;

        if (self->hrtf_count >= self->length)
        {
            self->hrtf_count = 0;
        }

        self->hrtf_input_tmp[self->hrtf_count] = in[i];

        self->hrtf_sample_count += 1;

        if (self->hrtf_sample_count >= self->length)
        {
            self->hrtf_sample_count = 0;
        }
    }
}

void asig_hrtf_destroy(asig_hrtf *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_hrtf_set_input(asig_hrtf *self, const asig_stream *input)
{
    if (!self || !self->base.samples || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_hrtf_set_azi(asig_hrtf *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->azi = value;
    self->azi_stream = source;

    return ASIG_OK;
}

asig_status asig_hrtf_set_ele(asig_hrtf *self, double value, const asig_stream *source)
{
    if (!self || !self->base.samples || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->ele = value;
    self->ele_stream = source;

    return ASIG_OK;
}
