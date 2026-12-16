/* SPDX-License-Identifier: ISC
 * Copyright (c) 2026 Olivier Belanger
 * Permission to use, copy, modify, and/or distribute this software for any purpose with or without fee is
 * hereby granted, provided that the above copyright notice and this permission notice appear in all copies.
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE
 * INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE
 * FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS
 * OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING
 * OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include "wasapi_backend.h"
#include "sine.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int show_device(void *object, const char *id, const char *name, int is_default)
{
    (void)object;
    printf("%s%s\n  %s\n", name, is_default ? " (default)" : "", id);

    return 1;
}

int main(int argc, char **argv)
{
    asig_server server = {0};
    asig_wasapi driver = {0};
    asig_sine sine = {0};
    asig_wasapi_config config = {0};
    int seconds = 1;
    int result = 1;
    for (int index = 1; index < argc; index++)
    {
        if (strcmp(argv[index], "--exclusive") == 0)
        {
            config.mode = ASIG_WASAPI_EXCLUSIVE;
        }
        else if (strcmp(argv[index], "--seconds") == 0 && index + 1 < argc)
        {
            seconds = atoi(argv[++index]);
            if (seconds <= 0)
            {
                return 1;
            }
        }
        else if (strcmp(argv[index], "--devices") == 0)
        {
            return asig_wasapi_enumerate(0, show_device, NULL) == ASIG_OK ? 0 : 1;
        }
        else if (strcmp(argv[index], "--validation") == 0)
        {
            return asig_wasapi_activate(&driver) == ASIG_INVALID_ARGUMENT &&
                asig_wasapi_close(&driver) == ASIG_OK ? 0 : 1;
        }
        else
        {
            fprintf(stderr, "Usage: %s [--exclusive] [--seconds N] [--devices] [--validation]\n", argv[0]);

            return 1;
        }
    }

    if (asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, 48000, 127, 2) != ASIG_OK ||
        asig_wasapi_open(&driver, &server, &config) != ASIG_OK ||
        asig_sine_init_from_server(&sine, &server, NULL) != ASIG_OK)
    {
        fprintf(stderr, "Cannot open the selected WASAPI mode at 48000 Hz.\n");
        goto cleanup;
    }

    asig_sine_set_freq(&sine, 440);
    asig_sine_set_mul(&sine, 0.05);
    if (asig_server_add(&server, asig_sine_get_stream(&sine)) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_sine_out(&sine, 0);
    if (asig_wasapi_activate(&driver) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_wasapi_info info;
    asig_wasapi_get_info(&driver, &info);
    printf(
        "WASAPI %s: %u Hz, %u-frame period, %u-frame device buffer, %d-bit %s, IAudioClient3=%d\n",
        info.mode == ASIG_WASAPI_SHARED ? "shared" : "exclusive",
        info.sample_rate,
        info.period_frames,
        info.buffer_frames,
        info.bits_per_sample,
        info.floating_point ? "float" : "PCM",
        info.low_latency_shared
    );
    for (int index = 0; index < seconds * 100 && asig_wasapi_is_usable(&driver); index++)
    {
        Sleep(10);
    }

    result = asig_wasapi_is_usable(&driver) ? 0 : 1;

cleanup:
    asig_wasapi_close(&driver);
    asig_sine_destroy(&sine);
    asig_server_destroy(&server);

    return result;
}
