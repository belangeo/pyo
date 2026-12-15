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

/* Private ALSA sequencer fixture; messages are forwarded only between this process's own ports. */
#define _POSIX_C_SOURCE 200809L

#include "portmidi_backend.h"

#include <alsa/asoundlib.h>
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Termination is requested by the Python fixture owner or the local test loop. */
static volatile sig_atomic_t stopping;

static void stop_requested(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

static void forward_events(snd_seq_t *sequence, int output)
{
    while (snd_seq_event_input_pending(sequence, 1) > 0)
    {
        snd_seq_event_t *event = NULL;
        if (snd_seq_event_input(sequence, &event) < 0)
        {
            break;
        }

        snd_seq_ev_set_source(event, output);
        snd_seq_ev_set_subs(event);
        snd_seq_ev_set_direct(event);
        snd_seq_event_output_direct(sequence, event);
        snd_seq_free_event(event);
    }
}

int main(int argc, char **argv)
{
    snd_seq_t *sequence = NULL;
    asig_portmidi driver = {0};
    asig_portmidi_config config = {0};
    int result = 1;
    int input_device = -1;
    int output_device = -1;
    int fixture = argc == 2 && strcmp(argv[1], "--fixture") == 0;
    char client_name[64];
    char source_name[64];
    char sink_name[64];
    snprintf(client_name, sizeof(client_name), "asig_test_%ld", (long)getpid());
    snprintf(source_name, sizeof(source_name), "asig_source_%ld", (long)getpid());
    snprintf(sink_name, sizeof(sink_name), "asig_sink_%ld", (long)getpid());
    if (snd_seq_open(&sequence, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0)
    {
        fprintf(stderr, "ALSA sequencer unavailable; private PortMidi loopback skipped.\n");

        return 77;
    }

    snd_seq_set_client_name(sequence, client_name);
    int sink = snd_seq_create_simple_port(
        sequence,
        sink_name,
        SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION
    );
    int source = snd_seq_create_simple_port(
        sequence,
        source_name,
        SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION
    );
    if (source < 0 || sink < 0)
    {
        goto cleanup;
    }

    signal(SIGTERM, stop_requested);
    signal(SIGINT, stop_requested);
    if (fixture)
    {
        printf("%s %s\n", source_name, sink_name);
        fflush(stdout);
        while (!stopping)
        {
            forward_events(sequence, source);
            struct timespec delay = {0, 1000000};
            nanosleep(&delay, NULL);
        }

        result = 0;
        goto cleanup;
    }

    if (asig_portmidi_acquire() != ASIG_OK)
    {
        goto cleanup;
    }

    for (int index = 0; index < asig_portmidi_device_count(); index++)
    {
        const PmDeviceInfo *info = asig_portmidi_device_info(index);
        if (info && info->input && strstr(info->name, source_name))
        {
            input_device = index;
        }

        if (info && info->output && strstr(info->name, sink_name))
        {
            output_device = index;
        }
    }

    config.input_devices = &input_device;
    config.input_count = 1;
    config.output_devices = &output_device;
    config.output_count = 1;
    config.input_filter = PM_FILT_ACTIVE | PM_FILT_CLOCK;
    if (input_device < 0 || output_device < 0 || asig_portmidi_open(&driver, &config) != ASIG_OK)
    {
        asig_portmidi_release();
        goto cleanup;
    }

    asig_portmidi_release();
    unsigned char sysex[4] = {0xF0, 0x7D, 1, 0xF7};
    if (asig_portmidi_note(&driver, 60, 80, 1, 25) != ASIG_OK ||
        asig_portmidi_send(&driver, output_device, Pm_Message(0xB0, 7, 96), 35) != ASIG_OK ||
        asig_portmidi_send_sysex(&driver, output_device, sysex, sizeof(sysex), 45) != ASIG_OK)
    {
        goto cleanup;
    }

    int notes = 0;
    int controllers = 0;
    int sysex_words = 0;
    for (int attempt = 0; attempt < 5000 && (notes < 2 || !controllers || !sysex_words); attempt++)
    {
        asig_midi_event events[16];
        size_t count;
        forward_events(sequence, source);
        if (asig_portmidi_read(&driver, events, 16, &count) != ASIG_OK)
        {
            goto cleanup;
        }

        for (size_t index = 0; index < count; index++)
        {
            uint32_t message = (uint32_t)events[index].message;
            if ((message & 255) == 0x90 && ((message >> 8) & 255) == 60)
            {
                notes++;
            }

            if (message == (uint32_t)Pm_Message(0xB0, 7, 96))
            {
                controllers++;
            }

            if (message == UINT32_C(0xF7017DF0))
            {
                sysex_words++;
            }
        }

        struct timespec delay = {0, 1000000};
        nanosleep(&delay, NULL);
    }

    if (notes == 2 && controllers == 1 && sysex_words == 1)
    {
        result = 0;
        puts("Private PortMidi note, controller, and SysEx loopback passed.");
    }
    else
    {
        fprintf(stderr, "Loopback received notes=%d controllers=%d sysex=%d\n", notes, controllers, sysex_words);
    }

cleanup:
    asig_portmidi_close(&driver);
    snd_seq_close(sequence);

    return result;
}
