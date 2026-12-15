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

/* Enable POSIX nanosleep for bounded integration-test waits. */
#define _POSIX_C_SOURCE 200809L

#include "pulse_backend.h"
#include "sine.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Statistics are read after deactivation; atomic progress supports bounded capture waits. */
typedef struct
{
    asig_server *server;
    double energy;
    double first_channel_energy;
    unsigned long blocks;
    asig_pulse *driver;
    int stop_in_callback;
    atomic_int signal_seen;
} capture_state;

static void pause_briefly(void)
{
    struct timespec delay = {0, 10000000};
    nanosleep(&delay, NULL);
}

static void observe(void *context, const asig_sample *input, float *output)
{
    capture_state *state = context;
    int frame;
    for (frame = 0; frame < state->server->buffer_size; frame++)
    {
        state->first_channel_energy += input[frame * 2] * input[frame * 2];
        state->energy += input[frame * 2 + 1] * input[frame * 2 + 1];
    }

    memset(output, 0, (size_t)state->server->buffer_size * 2 * sizeof(*output));
    state->blocks++;
    if (state->blocks > 10 && state->energy > 1)
    {
        atomic_store(&state->signal_seen, 1);
    }
    if (state->stop_in_callback)
    {
        assert(asig_pulse_deactivate(state->driver) == ASIG_OK);
    }
}

static void validation(void)
{
    asig_pulse driver = {0};
    asig_server server = {0};
    asig_pulse_config config = {0};
    assert(asig_pulse_close(NULL) == ASIG_OK);
    assert(asig_pulse_close(&driver) == ASIG_OK);
    assert(asig_pulse_deactivate(&driver) == ASIG_OK);
    assert(!asig_pulse_is_usable(&driver));
    assert(asig_pulse_activate(&driver) == ASIG_INVALID_ARGUMENT);
    assert(asig_pulse_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 127, 2) == ASIG_OK);
    config.client_name = "asig_validation";
    config.server_name = "unix:/tmp/asig-deliberately-missing-pulse-socket";
    config.output_offset = 32;
    assert(asig_pulse_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    config.output_offset = 0;
    config.input_channels = -1;
    assert(asig_pulse_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    config.input_channels = 0;
    assert(asig_pulse_open(&driver, &server, &config) == ASIG_IO_ERROR);
    assert(!driver.state);
    assert(asig_pulse_close(&driver) == ASIG_OK);
    asig_server_destroy(&server);
}

int main(int argc, char **argv)
{
    asig_pulse source = {0};
    asig_pulse observer = {0};
    asig_server source_server = {0};
    asig_server observer_server = {0};
    asig_sine sine = {0};
    asig_pulse_config source_config = {0};
    asig_pulse_config observer_config = {0};
    capture_state state = {0};
    (void)argv;
    validation();
    if (argc > 1)
    {
        puts("PulseAudio argument/failure validation passed.");

        return 0;
    }

    assert(getenv("PULSE_SOURCE"));
    assert(asig_server_init(&source_server, NULL) == ASIG_OK);
    assert(asig_server_configure(&source_server, 44100, 127, 1) == ASIG_OK);
    source_config.client_name = "asig pulse source";
    source_config.output_offset = 1;
    assert(asig_pulse_open(&source, &source_server, &source_config) == ASIG_OK);
    assert(source_server.sampling_rate == 44100 && source_server.buffer_size == 127);
    assert(asig_pulse_open(&source, &source_server, &source_config) == ASIG_INVALID_ARGUMENT);
    assert(asig_sine_init_from_server(&sine, &source_server, NULL) == ASIG_OK);
    asig_sine_set_mul(&sine, 0.1);
    asig_sine_set_freq(&sine, 440);
    asig_sine_out(&sine, 0);
    assert(asig_server_add(&source_server, asig_sine_get_stream(&sine)) == ASIG_OK);
    assert(asig_server_init(&observer_server, NULL) == ASIG_OK);
    assert(asig_server_configure(&observer_server, 48000, 113, 2) == ASIG_OK);
    observer_config.client_name = "asig pulse observer";
    observer_config.input_channels = 2;
    observer_config.hooks.context = &state;
    observer_config.hooks.render = observe;
    atomic_init(&state.signal_seen, 0);
    state.server = &observer_server;
    state.driver = &observer;
    assert(asig_pulse_open(&observer, &observer_server, &observer_config) == ASIG_OK);
    assert(asig_pulse_activate(&observer) == ASIG_OK);
    assert(asig_pulse_activate(&source) == ASIG_OK);
    assert(asig_pulse_activate(&source) == ASIG_OK);
    for (int index = 0; index < 500 && !atomic_load(&state.signal_seen); index++)
    {
        pause_briefly();
    }

    assert(asig_pulse_deactivate(&source) == ASIG_OK);
    assert(asig_pulse_deactivate(&observer) == ASIG_OK);
    assert(state.blocks > 10 && state.energy > 1);
    assert(state.first_channel_energy < state.energy * 0.00001);
    unsigned long elapsed = source_server.elapsed_samples;
    assert(elapsed > 0);
    for (int index = 0; index < 10; index++)
    {
        pause_briefly();
    }

    assert(source_server.elapsed_samples == elapsed);
    assert(asig_pulse_activate(&source) == ASIG_OK);
    for (int index = 0; index < 30; index++)
    {
        pause_briefly();
    }

    assert(asig_pulse_deactivate(&source) == ASIG_OK);
    assert(source_server.elapsed_samples > elapsed);

    /* A callback may stop its own driver without waiting on its own mainloop. */
    state.stop_in_callback = 1;
    unsigned long blocks = state.blocks;
    assert(asig_pulse_activate(&observer) == ASIG_OK);
    for (int index = 0; index < 20; index++)
    {
        pause_briefly();
    }

    assert(asig_pulse_deactivate(&observer) == ASIG_OK);
    assert(state.blocks == blocks + 1);
    assert(asig_pulse_close(&observer) == ASIG_OK);
    assert(asig_pulse_close(&source) == ASIG_OK);
    assert(asig_pulse_close(&source) == ASIG_OK);
    assert(asig_pulse_open(&source, &source_server, &source_config) == ASIG_OK);
    assert(asig_pulse_close(&source) == ASIG_OK);
    asig_sine_destroy(&sine);
    asig_server_destroy(&source_server);
    asig_server_destroy(&observer_server);
    puts("PulseAudio playback, capture, resampling, offsets, stop/restart, and reopen passed.");

    return 0;
}
