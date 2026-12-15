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

#include "asig.h"

#include <math.h>
#include <stdio.h>

int main(void)
{
    asig_server server = {0};
    asig_sine source = {0};
    asig_pv_anal analysis = {0};
    asig_pv_verb reverb = {0};
    asig_pv_synth dry = {0}, wet = {0};
    int result = 1;
    if (asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, 48000, 64, 1) != ASIG_OK ||
        asig_sine_init_from_server(&source, &server, NULL) != ASIG_OK ||
        asig_pv_anal_init_from_server(
            &analysis,
            &server,
            &source.base.stream,
            256,
            4,
            ASIG_WINDOW_HANN,
            NULL
        ) != ASIG_OK ||
        asig_pv_verb_init_from_server(&reverb, &server, &analysis.base.pv, NULL) != ASIG_OK ||
        asig_pv_synth_init_from_server(&dry, &server, &analysis.base.pv, ASIG_WINDOW_HANN, NULL) != ASIG_OK ||
        asig_pv_synth_init_from_server(&wet, &server, &reverb.base.pv, ASIG_WINDOW_HANN, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_sine_set_freq(&source, 3000);
    asig_pv_verb_set_revtime(&reverb, .95, NULL);
    asig_pv_verb_set_damp(&reverb, .7, NULL);
    asig_stream *streams[] = {
        &source.base.stream, &analysis.base.stream, &reverb.base.stream,
        &dry.base.stream, &wet.base.stream
    };
    for (size_t i = 0; i < sizeof(streams) / sizeof(*streams); i++)
    {
        if (asig_server_add(&server, streams[i]) != ASIG_OK)
        {
            goto cleanup;
        }

        asig_stream_start(streams[i], 0, 0, 0, 0);
    }

    float output[64];
    double dry_peak = 0, wet_peak = 0, tail_peak = 0;
    for (int block = 0; block < 160; block++)
    {
        if (block == 48)
        {
            asig_object_set_mul(&source.base, 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 64; i++)
        {
            double d = fabs(dry.base.data[i]), w = fabs(wet.base.data[i]);
            if (!isfinite(d) || !isfinite(w))
            {
                goto cleanup;
            }

            if (d > dry_peak)
            {
                dry_peak = d;
            }

            if (w > wet_peak)
            {
                wet_peak = w;
            }

            if (block >= 56 && w > tail_peak)
            {
                tail_peak = w;
            }
        }
    }

    if (dry_peak <= 0 || wet_peak <= 0 || tail_peak <= 0)
    {
        goto cleanup;
    }

    printf("PVAnal -> PVVerb -> PVSynth: dry %.6f, wet %.6f, tail %.6f\n", dry_peak, wet_peak, tail_peak);
    result = 0;

cleanup:
    asig_pv_synth_destroy(&wet);
    asig_pv_synth_destroy(&dry);
    asig_pv_verb_destroy(&reverb);
    asig_pv_anal_destroy(&analysis);
    asig_sine_destroy(&source);
    asig_server_destroy(&server);
    return result;
}
