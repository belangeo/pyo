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

/* JACK integration requires an explicitly supplied dummy server; validation does not. */

/* Enable POSIX nanosleep for bounded integration-test waits. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif // _WIN32

#include "jack_backend.h"
#include "sine.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32

#include <windows.h>

#endif // _WIN32

/* Audio/MIDI observer state, read after deactivation except for atomic progress counters. */
typedef struct
{
    jack_client_t *client;
    asig_server *server;
    jack_port_t *audio[3];
    jack_port_t *capture[2];
    jack_port_t *midi;
    atomic_int blocks;
    atomic_int received;
    atomic_int enabled;
    atomic_int transport_rolling;
    atomic_int unavailable;
    double energy;
    double leading_energy;
    double right_energy;
    int midi_count;
    unsigned char midi_data[16][3];
    size_t midi_sizes[16];
    uint32_t midi_frames[16];
} probe_state;

static void pause_briefly(void)
{
#ifdef _WIN32
    Sleep(10);
#else
    struct timespec delay = {0, 10000000};
    nanosleep(&delay, NULL);
#endif // _WIN32
}

static int probe_process(jack_nframes_t frames, void *object)
{
    probe_state *probe = object;
    float *audio[3];
    float *capture[2];
    void *midi = jack_port_get_buffer(probe->midi, frames);
    uint32_t count = jack_midi_get_event_count(midi);
    uint32_t index;
    int channel;
    for (channel = 0; channel < 3; channel++)
    {
        audio[channel] = jack_port_get_buffer(probe->audio[channel], frames);
    }

    for (channel = 0; channel < 2; channel++)
    {
        capture[channel] = jack_port_get_buffer(probe->capture[channel], frames);
    }

    for (index = 0; index < frames; index++)
    {
        probe->leading_energy += audio[0][index] * audio[0][index];
        probe->energy += audio[1][index] * audio[1][index];
        probe->right_energy += audio[2][index] * audio[2][index];
        capture[0][index] = 0.25f;
        capture[1][index] = -0.5f;
    }

    for (index = 0; index < count; index++)
    {
        jack_midi_event_t event;
        if (jack_midi_event_get(&event, midi, index) == 0)
        {
            int slot = probe->midi_count++;
            if (slot < 16)
            {
                probe->midi_sizes[slot] = event.size;
                probe->midi_frames[slot] = event.time;
                memcpy(probe->midi_data[slot], event.buffer, event.size > 3 ? 3 : event.size);
            }
        }
    }

    atomic_fetch_add(&probe->blocks, 1);

    return 0;
}

static int enabled(void *context)
{
    probe_state *probe = context;

    return atomic_load(&probe->enabled);
}

static void transport_changed(void *context, jack_transport_state_t state)
{
    probe_state *probe = context;
    if (state == JackTransportRolling)
    {
        atomic_fetch_add(&probe->transport_rolling, 1);
    }
}

static void unavailable(void *context)
{
    probe_state *probe = context;
    atomic_fetch_add(&probe->unavailable, 1);
}

static void receive_midi(void *context, uint32_t frame, const unsigned char *data, size_t size)
{
    probe_state *probe = context;
    (void)frame;
    (void)data;
    assert(size >= 1 && size <= 3);
    atomic_fetch_add(&probe->received, 1);
}

static void echo_input(void *context, const asig_sample *input, float *output)
{
    probe_state *probe = context;
    asig_server *server = probe->server;
    int frame;
    for (frame = 0; frame < server->buffer_size; frame++)
    {
        output[frame * 2] = (float)input[frame * 2];
        output[frame * 2 + 1] = (float)input[frame * 2 + 1];
    }

    server->elapsed_samples += server->buffer_size;
}

static void wait_blocks(probe_state *probe, int blocks)
{
    int initial = atomic_load(&probe->blocks);
    int attempts;
    for (attempts = 0; attempts < 500 && atomic_load(&probe->blocks) < initial + blocks; attempts++)
    {
        pause_briefly();
    }

    assert(atomic_load(&probe->blocks) >= initial + blocks);
}

static void validation(void)
{
    asig_jack driver = {0};
    asig_server server = {0};
    asig_jack_config config = {0};
    unsigned char message[3] = {0x90, 60, 100};
    assert(asig_jack_close(NULL) == ASIG_OK);
    assert(asig_jack_close(&driver) == ASIG_OK);
    assert(asig_jack_deactivate(&driver) == ASIG_OK);
    assert(!asig_jack_is_usable(&driver));
    assert(asig_jack_activate(&driver) == ASIG_INVALID_ARGUMENT);
    assert(asig_jack_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    assert(asig_jack_send_midi(&driver, 0, message, 3) == ASIG_INVALID_ARGUMENT);
    assert(asig_jack_connect(&driver, NULL, "missing") == ASIG_INVALID_ARGUMENT);
    assert(asig_jack_rename(&driver, NULL, "name") == ASIG_INVALID_ARGUMENT);
    assert(asig_jack_autoconnect(&driver, 1, 1) == ASIG_INVALID_ARGUMENT);
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 64, 2) == ASIG_OK);
    config.client_name = "asig_missing";
    config.no_start_server = 1;
    config.server_name = "asig_deliberately_missing_server";
    assert(asig_jack_open(&driver, &server, &config) == ASIG_IO_ERROR);
    assert(!driver.state && !driver.client);
    assert(asig_jack_close(&driver) == ASIG_OK);
    asig_server_destroy(&server);
}

int main(int argc, char **argv)
{
    asig_jack driver = {0};
    asig_server server = {0};
    asig_sine sine = {0};
    asig_jack_config config = {0};
    probe_state probe = {0};
    jack_status_t jack_status;
    unsigned char note[3] = {0x90, 60, 100};
    unsigned char program[2] = {0xC0, 7};
    unsigned char clock_byte = 0xF8;
    int channel;
    (void)argv;
    validation();
    if (argc > 1)
    {
        puts("JACK argument/failure validation passed.");

        return 0;
    }

    probe.server = &server;
    atomic_init(&probe.blocks, 0);
    atomic_init(&probe.received, 0);
    atomic_init(&probe.enabled, 0);
    atomic_init(&probe.transport_rolling, 0);
    atomic_init(&probe.unavailable, 0);
    probe.client = jack_client_open("asig_probe", JackNoStartServer, &jack_status);
    assert(probe.client);
    for (channel = 0; channel < 3; channel++)
    {
        char name[32];
        snprintf(name, sizeof(name), "listen_%d", channel);
        probe.audio[channel] = jack_port_register(probe.client, name, JACK_DEFAULT_AUDIO_TYPE, JackPortIsInput, 0);
        assert(probe.audio[channel]);
    }

    for (channel = 0; channel < 2; channel++)
    {
        char name[32];
        snprintf(name, sizeof(name), "capture_%d", channel);
        probe.capture[channel] = jack_port_register(probe.client, name, JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput, 0);
        assert(probe.capture[channel]);
    }

    probe.midi = jack_port_register(probe.client, "midi", JACK_DEFAULT_MIDI_TYPE, JackPortIsInput, 0);
    assert(probe.midi);
    assert(jack_set_process_callback(probe.client, probe_process, &probe) == 0);
    assert(jack_activate(probe.client) == 0);
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 44100, 64, 2) == ASIG_OK);
    config.client_name = "asig_test";
    config.no_start_server = 1;
    config.input_channels = 2;
    config.input_offset = 1;
    config.output_offset = 1;
    config.midi = 1;
    config.hooks.context = &probe;
    config.hooks.midi = receive_midi;
    config.hooks.enabled = enabled;
    config.hooks.transport = transport_changed;
    config.hooks.unavailable = unavailable;
    assert(asig_jack_open(&driver, &server, &config) == ASIG_OK);
    assert(asig_jack_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    for (channel = 0; channel < 512; channel++)
    {
        assert(asig_jack_send_midi(&driver, UINT64_MAX, note, 3) == ASIG_OK);
    }

    assert(asig_jack_send_midi(&driver, UINT64_MAX, note, 3) == ASIG_OUT_OF_MEMORY);
    assert(asig_jack_close(&driver) == ASIG_OK);
    assert(asig_jack_open(&driver, &server, &config) == ASIG_OK);
    assert(server.sampling_rate == jack_get_sample_rate(probe.client));
    assert(server.buffer_size == (int)jack_get_buffer_size(probe.client));
    assert(asig_sine_init_from_server(&sine, &server, NULL) == ASIG_OK);
    asig_sine_set_freq(&sine, 440);
    asig_sine_set_mul(&sine, 0.1);
    assert(asig_server_add(&server, asig_sine_get_stream(&sine)) == ASIG_OK);
    asig_sine_out(&sine, 0);
    assert(asig_jack_rename(&driver, driver.output_ports[1], "tone") == ASIG_OK);
    /* Keep rendering gated while making connections so the first MIDI block is observable. */
    assert(asig_jack_activate(&driver) == ASIG_OK);
    for (channel = 0; channel < 3; channel++)
    {
        asig_status status = asig_jack_connect(
            &driver,
            driver.output_ports[channel],
            jack_port_name(probe.audio[channel])
        );
        assert(status == ASIG_OK);
    }

    assert(asig_jack_connect(&driver, driver.midi_output_port, jack_port_name(probe.midi)) == ASIG_OK);
    assert(asig_jack_connect(&driver, driver.midi_input_port, jack_port_name(driver.midi_output_port)) == ASIG_OK);
    assert(asig_jack_send_midi(&driver, 2, program, 2) == ASIG_OK);
    assert(asig_jack_send_midi(&driver, 1, note, 3) == ASIG_OK);
    assert(asig_jack_send_midi(&driver, 2, &clock_byte, 1) == ASIG_OK);
    assert(asig_jack_send_midi(&driver, (uint64_t)server.buffer_size * 5 + 3, note, 3) == ASIG_OK);
    assert(asig_jack_send_midi(&driver, 0, note, 0) == ASIG_INVALID_ARGUMENT);
    assert(asig_jack_send_midi(&driver, 0, note, 4) == ASIG_INVALID_ARGUMENT);
    assert(asig_jack_activate(&driver) == ASIG_OK);
    assert(asig_jack_activate(&driver) == ASIG_OK);
    atomic_store(&probe.enabled, 1);
    jack_transport_start(probe.client);
    wait_blocks(&probe, 30);
    jack_transport_stop(probe.client);
    assert(asig_jack_deactivate(&driver) == ASIG_OK);
    assert(jack_deactivate(probe.client) == 0);
    assert(probe.energy > 0.1 && probe.leading_energy == 0 && probe.right_energy == 0);
    assert(probe.midi_count == 4);
    assert(atomic_load(&probe.received) == 4);
    assert(probe.midi_sizes[0] == 3 && probe.midi_data[0][0] == 0x90 && probe.midi_frames[0] == 1);
    assert(probe.midi_sizes[1] == 2 && probe.midi_data[1][0] == 0xC0 && probe.midi_frames[1] == 2);
    assert(probe.midi_sizes[2] == 1 && probe.midi_data[2][0] == 0xF8 && probe.midi_frames[2] == 2);
    assert(probe.midi_frames[3] == 3);
    assert(server.elapsed_samples > 0);
    assert(atomic_load(&probe.transport_rolling) > 0);
    /* Stop requests are visible through the same transport state used by the driver. */
    assert(jack_transport_query(probe.client, NULL) == JackTransportStopped);
    asig_jack_close(&driver);
    asig_sine_destroy(&sine);

    /* Reopen after cleanup and verify duplex channel offsets with a host render callback. */
    config.hooks.context = &probe;
    config.hooks.midi = NULL;
    config.hooks.enabled = NULL;
    config.hooks.transport = NULL;
    config.hooks.unavailable = unavailable;
    config.hooks.render = echo_input;
    assert(asig_jack_open(&driver, &server, &config) == ASIG_OK);
    probe.energy = 0;
    probe.right_energy = 0;
    probe.leading_energy = 0;
    assert(jack_activate(probe.client) == 0);
    assert(asig_jack_activate(&driver) == ASIG_OK);
    for (channel = 0; channel < 3; channel++)
    {
        asig_status status = asig_jack_connect(
            &driver,
            driver.output_ports[channel],
            jack_port_name(probe.audio[channel])
        );
        assert(status == ASIG_OK);
    }

    for (channel = 0; channel < 2; channel++)
    {
        asig_status status = asig_jack_connect(
            &driver,
            driver.input_ports[channel + 1],
            jack_port_name(probe.capture[channel])
        );
        assert(status == ASIG_OK);
    }

    assert(asig_jack_activate(&driver) == ASIG_OK);
    wait_blocks(&probe, 30);
    assert(asig_jack_deactivate(&driver) == ASIG_OK);
    assert(jack_deactivate(probe.client) == 0);
    assert(probe.energy > 1 && probe.leading_energy == 0);
    assert(fabs(probe.right_energy / probe.energy - 4) < 0.0001);

    /* A live buffer change must silence instead of accessing old allocations. */
    assert(asig_jack_activate(&driver) == ASIG_OK);
    assert(jack_set_buffer_size(probe.client, (jack_nframes_t)server.buffer_size * 2) == 0);
    for (channel = 0; channel < 100 && asig_jack_is_usable(&driver); channel++)
    {
        pause_briefly();
    }

    assert(!asig_jack_is_usable(&driver));
    assert(atomic_load(&probe.unavailable) == 1);
    assert(asig_jack_deactivate(&driver) == ASIG_OK);
    assert(asig_jack_activate(&driver) == ASIG_IO_ERROR);
    assert(jack_set_buffer_size(probe.client, (jack_nframes_t)server.buffer_size) == 0);
    assert(asig_jack_close(&driver) == ASIG_OK);
    assert(asig_jack_close(&driver) == ASIG_OK);
    assert(jack_client_close(probe.client) == 0);
    asig_server_destroy(&server);
    puts("JACK audio, duplex offsets, MIDI timing, reopen, and configuration-change tests passed.");

    return 0;
}
