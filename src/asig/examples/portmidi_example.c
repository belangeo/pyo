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

/* Enable POSIX sleep while scheduled note messages are delivered. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif // _WIN32

#include "portmidi_backend.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32

#include <windows.h>

#endif // _WIN32

int main(int argc, char **argv)
{
    asig_portmidi driver = {0};
    if (argc == 2 && strcmp(argv[1], "--validation") == 0)
    {
        return asig_portmidi_close(&driver) == ASIG_OK ? 0 : 1;
    }

    if (argc == 3 && strcmp(argv[1], "--note") == 0)
    {
        int device = atoi(argv[2]);
        asig_portmidi_config config = {0};
        config.output_devices = &device;
        config.output_count = 1;
        if (asig_portmidi_open(&driver, &config) != ASIG_OK)
        {
            fprintf(stderr, "Cannot open the selected MIDI output.\n");

            return 1;
        }

        asig_status status = asig_portmidi_note(&driver, 60, 80, 1, 200);
#ifdef _WIN32
        Sleep(300);
#else
        struct timespec delay = {0, 300000000};
        nanosleep(&delay, NULL);
#endif // _WIN32
        asig_portmidi_close(&driver);

        return status == ASIG_OK ? 0 : 1;
    }

    if (argc != 1)
    {
        fprintf(stderr, "Usage: %s [--note DEVICE]\n", argv[0]);

        return 1;
    }

    if (asig_portmidi_acquire() != ASIG_OK)
    {
        return 1;
    }

    for (int index = 0; index < asig_portmidi_device_count(); index++)
    {
        const PmDeviceInfo *info = asig_portmidi_device_info(index);
        if (info)
        {
            printf("%d: %s (%s, input %d, output %d)\n", index, info->name, info->interf, info->input, info->output);
        }
    }

    return asig_portmidi_release() == ASIG_OK ? 0 : 1;
}
