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

/* C-only, offline stereo synthesizer. Usage: render_chain output.wav */

#include "asig.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

/* Number of samples processed in each rendering block. */
#define FRAMES 64
/* Base sampling rate for the standalone rendering example. */
#define SAMPLE_RATE 48000
/* Number of blocks needed to render two seconds. */
#define BLOCKS 1500 /* Two seconds. */

int main(int argc, char **argv)
{
    asig_server server = {0};
    asig_sine lfo = {0}, carrier = {0};
    asig_chorus chorus = {0};
    float output[FRAMES * 2];
    double energy = 0;
    int b, i, ok = 1;
    const char *path = argc > 1 ? argv[1] : "render_chain.wav";
    asig_soundfile file = {0};
    asig_soundfile_info info = {0};
    if (asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, SAMPLE_RATE, FRAMES, 2) != ASIG_OK ||
        asig_sine_init(&lfo, SAMPLE_RATE, FRAMES, NULL) != ASIG_OK ||
        asig_sine_init(&carrier, SAMPLE_RATE, FRAMES, NULL) != ASIG_OK ||
        asig_chorus_init(&chorus, SAMPLE_RATE, FRAMES, asig_sine_get_stream(&carrier), NULL) != ASIG_OK)
    {
        ok = 0;
        goto cleanup;
    }

    asig_sine_set_freq(&lfo, .3);
    asig_sine_set_mul(&lfo, 300);
    asig_sine_set_add(&lfo, 440);
    asig_sine_set_freq_stream(&carrier, asig_sine_get_stream(&lfo));
    asig_sine_set_mul(&carrier, .15);
    asig_chorus_set_depth(&chorus, 1.5);
    asig_chorus_set_feedback(&chorus, .4);
    asig_chorus_set_mix(&chorus, .6);
    asig_sine_play(&lfo);
    asig_sine_out(&carrier, 1); /* Dry signal, right. */
    asig_chorus_out(&chorus, 0); /* Effect signal, left. */
    if (asig_server_add(&server, asig_sine_get_stream(&lfo)) != ASIG_OK ||
        asig_server_add(&server, asig_sine_get_stream(&carrier)) != ASIG_OK ||
        asig_server_add(&server, asig_chorus_get_stream(&chorus)) != ASIG_OK)
    {
        ok = 0;
        goto cleanup;
    }

    info.channels = 2;
    info.sample_rate = SAMPLE_RATE;
    info.format = ASIG_FORMAT_WAV | ASIG_FORMAT_PCM_16;
    if (asig_soundfile_open(&file, path, ASIG_SOUNDFILE_WRITE, &info, NULL) != ASIG_OK)
    {
        ok = 0;
        goto cleanup;
    }

    for (b = 0; b < BLOCKS; ++b)
    {
        asig_server_process(&server, output, NULL, NULL);
        for (i = 0; i < FRAMES * 2; ++i)
        {
            double value = output[i];
            int pcm;
            if (!isfinite(value))
            {
                ok = 0;
                goto cleanup;
            }

            energy += value * value;
            if (value > 1)
            {
                value = 1;
            }
            else if (value < -1)
            {
                value = -1;
            }

            pcm = (int)(value * 32767);
            /* Preserve this example's historical PCM quantization before shared encoding. */
            output[i] = (float)(pcm / 32768.0);
        }

        size_t written = 0;
        if (asig_soundfile_write_float(&file, output, FRAMES, &written) != ASIG_OK || written != FRAMES)
        {
            ok = 0;
            goto cleanup;
        }
    }

    if (server.elapsed_samples != BLOCKS * FRAMES || energy <= 0)
    {
        ok = 0;
    }

cleanup:
    if (asig_soundfile_close(&file) != ASIG_OK)
    {
        ok = 0;
    }

    asig_chorus_destroy(&chorus);
    asig_sine_destroy(&carrier);
    asig_sine_destroy(&lfo);
    asig_server_destroy(&server);
    if (!ok)
    {
        fprintf(stderr, "Could not render %s\n", path);
        return 1;
    }

    printf("Rendered %s: stereo, %d Hz, %d frames, energy %.9g\n",
        path, SAMPLE_RATE, BLOCKS * FRAMES, energy);

    return 0;
}
