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

/* Enable POSIX sleep for this C99 standalone device host. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif // _WIN32

#include "portaudio_backend.h"
#include "sine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32

#include <windows.h>

#endif // _WIN32

int main(int argc, char **argv)
{
    asig_server server = {0};
    asig_portaudio driver = {0};
    asig_sine sine = {0};
    asig_portaudio_config config = {0};
    int result = 1;
    int seconds = 0;
    if (argc == 2 && strcmp(argv[1], "--validation") == 0)
    {
        return asig_portaudio_version() > 0 && asig_portaudio_close(&driver) == ASIG_OK ? 0 : 1;
    }

    if (argc == 2 && strcmp(argv[1], "--list") == 0)
    {
        if (asig_portaudio_acquire() != paNoError)
        {
            return 1;
        }

        for (int index = 0; index < asig_portaudio_device_count(); index++)
        {
            const PaDeviceInfo *info = asig_portaudio_device_info(index);
            if (info)
            {
                printf("%d: %s (input %d, output %d)\n", index, info->name,
                    info->maxInputChannels, info->maxOutputChannels);
            }
        }

        return asig_portaudio_release() == paNoError ? 0 : 1;
    }

    if (argc == 3 && strcmp(argv[1], "--seconds") == 0)
    {
        seconds = atoi(argv[2]);
        if (seconds <= 0)
        {
            return 1;
        }
    }
    else if (argc != 1)
    {
        fprintf(stderr, "Usage: %s [--list | --seconds N]\n", argv[0]);

        return 1;
    }

    config.input_device = config.output_device = -1;
    if (asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, 48000, 64, 2) != ASIG_OK ||
        asig_portaudio_open(&driver, &server, &config) != ASIG_OK ||
        asig_sine_init_from_server(&sine, &server, NULL) != ASIG_OK)
    {
        fprintf(stderr, "Cannot open PortAudio output device.\n");
        goto cleanup;
    }

    asig_sine_set_freq(&sine, 440);
    asig_sine_set_mul(&sine, .1);
    asig_sine_out(&sine, 0);
    if (asig_server_add(&server, asig_sine_get_stream(&sine)) != ASIG_OK ||
        asig_portaudio_activate(&driver) != ASIG_OK)
    {
        goto cleanup;
    }

    puts("PortAudio: playing 440 Hz on the first output channel.");
    if (seconds)
    {
        time_t deadline = time(NULL) + seconds;
        while (time(NULL) < deadline)
        {
#ifdef _WIN32
            Sleep(10);
#else
            struct timespec delay = {0, 10000000};
            nanosleep(&delay, NULL);
#endif // _WIN32
        }
    }
    else
    {
        puts("Press Enter to stop.");
        getchar();
    }

    result = 0;

cleanup:
    if (asig_portaudio_close(&driver) != ASIG_OK)
    {
        result = 1;
    }

    asig_sine_destroy(&sine);
    asig_server_destroy(&server);

    return result;
}
