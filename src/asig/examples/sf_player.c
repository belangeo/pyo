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
    const char *path = "asig-player-example.wav";
    asig_soundfile file = {0};
    asig_soundfile_info info = {0};
    asig_server server = {0};
    asig_sf_player player = {0};
    asig_output left = {0}, right = {0}, completion = {0};
    int result = 1;
    info.channels = 2;
    info.sample_rate = 48000;
    info.format = ASIG_FORMAT_WAV | ASIG_FORMAT_FLOAT;
    if (asig_soundfile_open(&file, path, ASIG_SOUNDFILE_WRITE, &info, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    float samples[320];
    for (int i = 0; i < 160; i++)
    {
        samples[2 * i] = (float)(sin(i * .1) * .2);
        samples[2 * i + 1] = -samples[2 * i];
    }

    size_t actual;
    if (asig_soundfile_write_float(&file, samples, 160, &actual) != ASIG_OK || actual != 160 ||
        asig_soundfile_close(&file) != ASIG_OK ||
        asig_soundfile_open(&file, path, ASIG_SOUNDFILE_READ, &info, NULL) != ASIG_OK ||
        info.channels != 2 || info.frames != 160 ||
        asig_soundfile_seek(&file, 30, SEEK_SET, NULL) != ASIG_OK ||
        asig_soundfile_read_float(&file, samples, 1, &actual) != ASIG_OK || actual != 1 ||
        asig_soundfile_close(&file) != ASIG_OK ||
        asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, 48000, 64, 2) != ASIG_OK ||
        asig_sf_player_init_from_server(&player, &server, path, NULL) != ASIG_OK ||
        asig_output_init(&left, 48000, 64, asig_multi_output_get_output(&player.base, 0), NULL) != ASIG_OK ||
        asig_output_init(&right, 48000, 64, asig_multi_output_get_output(&player.base, 1), NULL) != ASIG_OK ||
        asig_output_init(&completion, 48000, 64, asig_sf_player_get_completion(&player), NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_stream *streams[] = {&player.base.stream, &left.base.stream, &right.base.stream, &completion.base.stream};
    for (size_t i = 0; i < sizeof(streams) / sizeof(*streams); i++)
    {
        if (asig_server_add(&server, streams[i]) != ASIG_OK)
        {
            goto cleanup;
        }

        asig_stream_start(streams[i], 0, 0, i == 2 ? 1 : 0, i == 1 || i == 2);
    }

    asig_object_set_mul(&left.base, .5);
    asig_object_set_mul(&right.base, .5);
    double energy = 0;
    int pulses = 0;
    float audio[128];
    for (int block = 0; block < 5; block++)
    {
        asig_server_process(&server, audio, NULL, NULL);
        for (int i = 0; i < 64; i++)
        {
            energy += audio[i * 2] * audio[i * 2];
            pulses += completion.base.data[i] == 1;
            if (block >= 3 && (left.base.data[i] != 0 || right.base.data[i] != 0))
            {
                goto cleanup;
            }
        }
    }

    if (energy <= 0 || pulses != 1)
    {
        goto cleanup;
    }

    printf(
        "%s backend: WAV write/read/seek and stereo playback completed with one pulse.\n",
        asig_soundfile_has_sndfile() ? "libsndfile" : "Built-in WAV"
    );
    result = 0;
cleanup:
    asig_soundfile_close(&file);
    asig_output_destroy(&completion);
    asig_output_destroy(&right);
    asig_output_destroy(&left);
    asig_sf_player_destroy(&player);
    asig_server_destroy(&server);
    remove(path);

    return result;
}
