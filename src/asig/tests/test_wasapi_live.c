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

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Bounded progress and callback lifetime checks for opt-in physical endpoint tests. */
typedef struct
{
    asig_wasapi *driver;
    volatile LONG blocks;
} live_state;

static void render(void *context, const asig_sample *input, float *output)
{
    live_state *state = context;
    (void)input;
    memset(output, 0, 127 * 2 * sizeof(*output));
    assert(asig_wasapi_is_callback_thread(state->driver));
    assert(asig_wasapi_close(state->driver) == ASIG_INVALID_ARGUMENT);
    InterlockedIncrement(&state->blocks);
}

int main(int argc, char **argv)
{
    asig_server server = {0};
    asig_wasapi driver = {0};
    asig_wasapi_config config = {0};
    assert(asig_wasapi_close(NULL) == ASIG_OK);
    assert(asig_wasapi_close(&driver) == ASIG_OK);
    assert(asig_wasapi_deactivate(&driver) == ASIG_OK);
    assert(asig_wasapi_activate(&driver) == ASIG_INVALID_ARGUMENT);
    assert(!asig_wasapi_is_usable(&driver));
    assert(!asig_wasapi_is_callback_thread(&driver));
    assert(asig_wasapi_enumerate(0, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_wasapi_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 127, 2) == ASIG_OK);
    config.output_offset = 32;
    assert(asig_wasapi_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    config.output_offset = 0;
    config.output_device = "";
    assert(asig_wasapi_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    config.output_device = NULL;
    if (argc == 2 && strcmp(argv[1], "--validation") == 0)
    {
        asig_server_destroy(&server);

        return 0;
    }

    config.mode = argc == 2 && strcmp(argv[1], "--exclusive") == 0 ?
        ASIG_WASAPI_EXCLUSIVE : ASIG_WASAPI_SHARED;
    live_state state = {&driver, 0};
    config.hooks.context = &state;
    config.hooks.render = render;
    assert(asig_wasapi_open(&driver, &server, &config) == ASIG_OK);
    asig_wasapi_info info;
    assert(asig_wasapi_get_info(&driver, &info) == ASIG_OK);
    assert(info.mode == config.mode && info.sample_rate == 48000 && info.buffer_frames > 0);
    for (int repeat = 0; repeat < 2; repeat++)
    {
        LONG before = InterlockedCompareExchange(&state.blocks, 0, 0);
        assert(asig_wasapi_activate(&driver) == ASIG_OK);
        for (int wait = 0; wait < 200 && InterlockedCompareExchange(&state.blocks, 0, 0) < before + 4; wait++)
        {
            Sleep(10);
        }

        assert(asig_wasapi_deactivate(&driver) == ASIG_OK);
        assert(InterlockedCompareExchange(&state.blocks, 0, 0) >= before + 4);
        LONG stopped = InterlockedCompareExchange(&state.blocks, 0, 0);
        Sleep(20);
        assert(stopped == InterlockedCompareExchange(&state.blocks, 0, 0));
    }

    assert(asig_wasapi_close(&driver) == ASIG_OK);
    assert(asig_wasapi_close(&driver) == ASIG_OK);
    asig_server_destroy(&server);
    puts("WASAPI physical endpoint lifecycle passed");

    return 0;
}
