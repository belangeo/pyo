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

/* Standalone JACK synthesizer. Press Enter to quit; --seconds N runs for N seconds. */

/* Enable POSIX nanosleep on Unix hosts. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif // _WIN32

#include "jack_backend.h"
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
    asig_jack driver = {0};
    asig_sine sine = {0};
    asig_jack_config config = {0};
    int result = 1;
    int seconds = 0;
    if (argc == 3 && strcmp(argv[1], "--seconds") == 0)
    {
        seconds = atoi(argv[2]);
        if (seconds <= 0)
        {
            fprintf(stderr, "Seconds must be positive.\n");

            return 1;
        }
    }
    else if (argc != 1)
    {
        fprintf(stderr, "Usage: %s [--seconds N]\n", argv[0]);

        return 1;
    }

    config.client_name = "asig_sine";
    config.no_start_server = 1;
    if (asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, 48000, 64, 2) != ASIG_OK ||
        asig_jack_open(&driver, &server, &config) != ASIG_OK)
    {
        fprintf(stderr, "Cannot open JACK; start a JACK server first.\n");
        goto cleanup;
    }

    if (asig_sine_init_from_server(&sine, &server, NULL) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_sine_set_freq(&sine, 440);
    asig_sine_set_mul(&sine, 0.1);
    if (asig_server_add(&server, asig_sine_get_stream(&sine)) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_sine_out(&sine, 0);
    if (asig_jack_activate(&driver) != ASIG_OK)
    {
        goto cleanup;
    }

    if (asig_jack_autoconnect(&driver, 0, 1) != ASIG_OK)
    {
        fprintf(stderr, "Connect asig_sine:output_1 to a playback port manually.\n");
    }

    printf("JACK: %.0f Hz, %d frames. Playing 440 Hz on output_1.\n", server.sampling_rate, server.buffer_size);
    if (seconds)
    {
        /* C99-only timed example; clock() is CPU time, so use calendar time instead. */
        time_t deadline = time(NULL) + seconds;
        while (time(NULL) < deadline && asig_jack_is_usable(&driver))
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
        puts("Press Enter to quit.");
        getchar();
    }

    result = asig_jack_is_usable(&driver) ? 0 : 1;

cleanup:
    asig_jack_close(&driver);
    asig_sine_destroy(&sine);
    asig_server_destroy(&server);

    return result;
}
