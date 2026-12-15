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

#include "jack_backend.h"

#include <errno.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <jack/ringbuffer.h>

/* Maximum number of messages in either queue stage. */
#define ASIG_JACK_MIDI_CAPACITY 512

/* Short MIDI event with an absolute sample deadline. */
typedef struct
{
    uint64_t frame;
    size_t size;
    unsigned char data[3];
} asig_jack_midi_event;

/* Private allocation and processing state; flags cross JACK/control thread boundaries. */
struct asig_jack_state
{
    asig_server *server;
    asig_jack_config config;
    int frames;
    double sample_rate;
    int channels;
    int active;
    atomic_int shutdown;
    atomic_int configuration_changed;
    asig_sample *input;
    float *output;
    jack_ringbuffer_t *midi_queue;
    asig_jack_midi_event pending[ASIG_JACK_MIDI_CAPACITY];
    size_t pending_count;
};

static void asig_jack_shutdown(void *object)
{
    asig_jack *self = object;
    atomic_store(&self->state->shutdown, 1);
    if (self->state->config.hooks.unavailable)
    {
        self->state->config.hooks.unavailable(self->state->config.hooks.context);
    }
}

static int asig_jack_sample_rate(jack_nframes_t rate, void *object)
{
    asig_jack *self = object;
    if ((double)rate != self->state->sample_rate)
    {
        if (!atomic_exchange(&self->state->configuration_changed, 1) && self->state->config.hooks.unavailable)
        {
            self->state->config.hooks.unavailable(self->state->config.hooks.context);
        }
    }

    return 0;
}

static int asig_jack_buffer_size(jack_nframes_t frames, void *object)
{
    asig_jack *self = object;
    if (frames != (jack_nframes_t)self->state->frames)
    {
        if (!atomic_exchange(&self->state->configuration_changed, 1) && self->state->config.hooks.unavailable)
        {
            self->state->config.hooks.unavailable(self->state->config.hooks.context);
        }
    }

    return 0;
}

static void asig_jack_midi_output(asig_jack *self, jack_nframes_t frames)
{
    asig_jack_state *state = self->state;
    void *buffer = jack_port_get_buffer(self->midi_output_port, frames);
    uint64_t start = state->server->elapsed_samples;
    asig_jack_midi_event event;
    size_t index;
    size_t remaining = 0;

    while (state->pending_count < ASIG_JACK_MIDI_CAPACITY &&
           jack_ringbuffer_read_space(state->midi_queue) >= sizeof(event))
    {
        jack_ringbuffer_read(state->midi_queue, (char *)&event, sizeof(event));
        index = state->pending_count++;
        while (index > 0 && state->pending[index - 1].frame > event.frame)
        {
            state->pending[index] = state->pending[index - 1];
            index--;
        }

        state->pending[index] = event;
    }

    for (index = 0; index < state->pending_count; index++)
    {
        event = state->pending[index];
        if (event.frame <= start || event.frame - start < frames)
        {
            jack_nframes_t offset = event.frame <= start ? 0 : (jack_nframes_t)(event.frame - start);
            jack_midi_event_write(buffer, offset, event.data, event.size);
        }
        else
        {
            state->pending[remaining++] = event;
        }
    }

    state->pending_count = remaining;
}

static int asig_jack_process(jack_nframes_t frames, void *object)
{
    asig_jack *self = object;
    asig_jack_state *state = self->state;
    asig_jack_config *config = &state->config;
    int enabled = asig_jack_is_usable(self) && frames == (jack_nframes_t)state->frames;
    int channel;
    jack_nframes_t frame;

    /* Clear every port, including leading offset ports and idle MIDI cycles. */
    for (channel = 0; channel < state->channels + config->output_offset; channel++)
    {
        float *output = jack_port_get_buffer(self->output_ports[channel], frames);
        memset(output, 0, (size_t)frames * sizeof(*output));
    }

    if (self->midi_output_port)
    {
        jack_midi_clear_buffer(jack_port_get_buffer(self->midi_output_port, frames));
    }

    if (enabled && config->hooks.transport)
    {
        jack_transport_state_t transport = jack_transport_query(self->client, NULL);
        config->hooks.transport(config->hooks.context, transport);
    }

    if (enabled && config->hooks.enabled)
    {
        enabled = config->hooks.enabled(config->hooks.context);
    }

    if (!enabled)
    {
        return 0;
    }

    for (channel = 0; channel < config->input_channels; channel++)
    {
        const float *input = jack_port_get_buffer(self->input_ports[channel + config->input_offset], frames);
        for (frame = 0; frame < frames; frame++)
        {
            state->input[(size_t)frame * config->input_channels + channel] = input[frame];
        }
    }

    if (config->midi)
    {
        asig_jack_midi_output(self, frames);
        if (config->hooks.midi)
        {
            void *buffer = jack_port_get_buffer(self->midi_input_port, frames);
            uint32_t count = jack_midi_get_event_count(buffer);
            uint32_t index;
            for (index = 0; index < count; index++)
            {
                jack_midi_event_t event;
                if (jack_midi_event_get(&event, buffer, index) == 0 && event.size > 0 && event.size <= 3)
                {
                    config->hooks.midi(config->hooks.context, event.time, event.buffer, event.size);
                }
            }
        }
    }

    if (config->hooks.render)
    {
        config->hooks.render(config->hooks.context, state->input, state->output);
    }
    else
    {
        asig_server_process(state->server, state->output, NULL, NULL);
    }

    for (channel = 0; channel < state->channels; channel++)
    {
        float *output = jack_port_get_buffer(self->output_ports[channel + config->output_offset], frames);
        for (frame = 0; frame < frames; frame++)
        {
            output[frame] = state->output[(size_t)frame * state->channels + channel];
        }
    }

    return 0;
}

int asig_jack_is_usable(const asig_jack *self)
{
    return self && self->state && !atomic_load(&self->state->shutdown) &&
           !atomic_load(&self->state->configuration_changed);
}

asig_status asig_jack_activate(asig_jack *self)
{
    if (!self || !self->state)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!asig_jack_is_usable(self))
    {
        return ASIG_IO_ERROR;
    }

    if (!self->state->active)
    {
        if (jack_activate(self->client) != 0)
        {
            return ASIG_IO_ERROR;
        }

        self->state->active = 1;
    }

    return ASIG_OK;
}

asig_status asig_jack_deactivate(asig_jack *self)
{
    int result = 0;
    if (self && self->state && self->state->active)
    {
        if (!atomic_load(&self->state->shutdown))
        {
            result = jack_deactivate(self->client);
        }

        self->state->active = 0;
    }

    return result == 0 ? ASIG_OK : ASIG_IO_ERROR;
}

asig_status asig_jack_close(asig_jack *self)
{
    asig_status result;
    if (!self)
    {
        return ASIG_OK;
    }

    result = asig_jack_deactivate(self);
    if (self->client && jack_client_close(self->client) != 0)
    {
        result = ASIG_IO_ERROR;
    }

    if (self->state)
    {
        if (self->state->midi_queue)
        {
            jack_ringbuffer_free(self->state->midi_queue);
        }

        free(self->state->input);
        free(self->state->output);
        free(self->state);
    }

    free(self->input_ports);
    free(self->output_ports);
    memset(self, 0, sizeof(*self));

    return result;
}

asig_status asig_jack_open(asig_jack *self, asig_server *server, const asig_jack_config *config)
{
    asig_status result = ASIG_IO_ERROR;
    jack_status_t status;
    jack_options_t options;
    jack_nframes_t frames;
    jack_nframes_t rate;
    size_t input_count;
    size_t output_count;
    size_t index;
    char name[64];
    asig_jack_state *state;

    if (!self || self->state || self->client || !server || !config ||
        !config->client_name || !config->client_name[0] || server->nchnls <= 0 ||
        server->stream_count != 0 || config->input_channels < 0 || config->input_offset < 0 ||
        config->output_offset < 0 || config->input_channels > INT_MAX - config->input_offset ||
        server->nchnls > INT_MAX - config->output_offset)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    state = calloc(1, sizeof(*state));
    if (!state)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    self->state = state;
    atomic_init(&state->shutdown, 0);
    atomic_init(&state->configuration_changed, 0);
    state->server = server;
    state->config = *config;
    state->channels = server->nchnls;
    options = config->no_start_server ? JackNoStartServer : JackNullOption;
    if (config->server_name)
    {
        options |= JackServerName;
    }

    self->client = jack_client_open(config->client_name, options, &status, config->server_name);
    if (!self->client)
    {
        goto fail;
    }

    frames = jack_get_buffer_size(self->client);
    rate = jack_get_sample_rate(self->client);
    if (frames == 0 || frames > INT_MAX || rate == 0 || rate > INT_MAX)
    {
        goto fail;
    }

    result = asig_server_configure(server, rate, (int)frames, state->channels);
    if (result != ASIG_OK)
    {
        goto fail;
    }

    state->frames = (int)frames;
    state->sample_rate = rate;
    input_count = config->input_channels ? (size_t)config->input_channels + config->input_offset : 0;
    output_count = (size_t)state->channels + config->output_offset;
    if (input_count > SIZE_MAX / sizeof(*self->input_ports) - 1 ||
        output_count > SIZE_MAX / sizeof(*self->output_ports) - 1 ||
        (size_t)config->input_channels > SIZE_MAX / frames / sizeof(*state->input) ||
        (size_t)state->channels > SIZE_MAX / frames / sizeof(*state->output))
    {
        result = ASIG_INVALID_ARGUMENT;
        goto fail;
    }

    self->input_ports = calloc(input_count + 1, sizeof(*self->input_ports));
    self->output_ports = calloc(output_count + 1, sizeof(*self->output_ports));
    state->output = calloc((size_t)frames * state->channels, sizeof(*state->output));
    if (config->input_channels)
    {
        state->input = calloc((size_t)frames * config->input_channels, sizeof(*state->input));
    }

    if (!self->input_ports || !self->output_ports || !state->output || (config->input_channels && !state->input))
    {
        result = ASIG_OUT_OF_MEMORY;
        goto fail;
    }

    result = ASIG_IO_ERROR;
    for (index = 0; index < input_count; index++)
    {
        snprintf(name, sizeof(name), "input_%zu", index + 1);
        self->input_ports[index] = jack_port_register(self->client, name, JACK_DEFAULT_AUDIO_TYPE, JackPortIsInput, 0);
        if (!self->input_ports[index])
        {
            goto fail;
        }
    }

    for (index = 0; index < output_count; index++)
    {
        snprintf(name, sizeof(name), "output_%zu", index + 1);
        self->output_ports[index] = jack_port_register(
            self->client,
            name,
            JACK_DEFAULT_AUDIO_TYPE,
            JackPortIsOutput,
            0
        );
        if (!self->output_ports[index])
        {
            goto fail;
        }
    }

    if (config->midi)
    {
        state->midi_queue = jack_ringbuffer_create((ASIG_JACK_MIDI_CAPACITY + 1) * sizeof(asig_jack_midi_event));
        if (!state->midi_queue)
        {
            result = ASIG_OUT_OF_MEMORY;
            goto fail;
        }

        self->midi_input_port = jack_port_register(self->client, "input", JACK_DEFAULT_MIDI_TYPE, JackPortIsInput, 0);
        self->midi_output_port = jack_port_register(
            self->client,
            "output",
            JACK_DEFAULT_MIDI_TYPE,
            JackPortIsOutput,
            0
        );
        if (!self->midi_input_port || !self->midi_output_port)
        {
            goto fail;
        }
    }

    if (jack_set_process_callback(self->client, asig_jack_process, self) != 0 ||
        jack_set_sample_rate_callback(self->client, asig_jack_sample_rate, self) != 0 ||
        jack_set_buffer_size_callback(self->client, asig_jack_buffer_size, self) != 0)
    {
        goto fail;
    }

    jack_on_shutdown(self->client, asig_jack_shutdown, self);

    return ASIG_OK;

fail:
    asig_jack_close(self);

    return result;
}

asig_status asig_jack_send_midi(asig_jack *self, uint64_t frame, const unsigned char *data, size_t size)
{
    asig_jack_midi_event event = {0};
    if (!asig_jack_is_usable(self) || !self->state->midi_queue || !data || size == 0 || size > 3)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (jack_ringbuffer_read_space(self->state->midi_queue) >= ASIG_JACK_MIDI_CAPACITY * sizeof(event) ||
        jack_ringbuffer_write_space(self->state->midi_queue) < sizeof(event))
    {
        return ASIG_OUT_OF_MEMORY;
    }

    event.frame = frame;
    event.size = size;
    memcpy(event.data, data, size);
    jack_ringbuffer_write(self->state->midi_queue, (const char *)&event, sizeof(event));

    return ASIG_OK;
}

asig_status asig_jack_connect(asig_jack *self, jack_port_t *port, const char *external)
{
    int result;
    if (!asig_jack_is_usable(self) || !port || !external || !jack_port_is_mine(self->client, port))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (jack_port_flags(port) & JackPortIsInput)
    {
        result = jack_connect(self->client, external, jack_port_name(port));
    }
    else
    {
        result = jack_connect(self->client, jack_port_name(port), external);
    }

    return result == 0 || result == EEXIST ? ASIG_OK : ASIG_IO_ERROR;
}

asig_status asig_jack_rename(asig_jack *self, jack_port_t *port, const char *name)
{
    int result;
    if (!asig_jack_is_usable(self) || !port || !name || !name[0] || !jack_port_is_mine(self->client, port))
    {
        return ASIG_INVALID_ARGUMENT;
    }

#ifdef JACK_OLD_API
    result = jack_port_set_name(port, name);
#else
    result = jack_port_rename(self->client, port, name);
#endif // JACK_OLD_API

    return result == 0 ? ASIG_OK : ASIG_IO_ERROR;
}

static asig_status asig_jack_connect_system(asig_jack *self, jack_port_t **local, unsigned long flags)
{
    const char **ports = jack_get_ports(self->client, "system", JACK_DEFAULT_AUDIO_TYPE, flags);
    asig_status result = ASIG_OK;
    size_t index;
    if (!ports)
    {
        return ASIG_IO_ERROR;
    }

    for (index = 0; local[index] && ports[index]; index++)
    {
        if (asig_jack_connect(self, local[index], ports[index]) != ASIG_OK)
        {
            result = ASIG_IO_ERROR;
        }
    }

    jack_free(ports);

    return result;
}

asig_status asig_jack_autoconnect(asig_jack *self, int capture, int playback)
{
    asig_status result = ASIG_OK;
    if (!asig_jack_is_usable(self))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (capture && self->state->config.input_channels &&
        asig_jack_connect_system(self, self->input_ports, JackPortIsOutput) != ASIG_OK)
    {
        result = ASIG_IO_ERROR;
    }

    if (playback && asig_jack_connect_system(self, self->output_ports, JackPortIsInput) != ASIG_OK)
    {
        result = ASIG_IO_ERROR;
    }

    return result;
}
