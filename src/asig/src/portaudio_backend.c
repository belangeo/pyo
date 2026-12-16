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

/* Enable POSIX thread and sleep declarations for the private synchronization helpers. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif // _WIN32

#include "portaudio_backend.h"
#include "backend_thread.h"

#if ASIG_PORTAUDIO_ASIO

#include <pa_asio.h>

#endif // ASIG_PORTAUDIO_ASIO

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Guard process-wide library initialization and termination. */
static asig_backend_mutex portaudio_mutex = ASIG_BACKEND_MUTEX_INITIALIZER;
/* Number of independent device/query leases held by this library instance. */
static unsigned int portaudio_references;
/* Driver currently rendering on this thread; used to avoid stopping a callback from inside itself. */
static ASIG_BACKEND_THREAD_LOCAL asig_portaudio *portaudio_processing;

/* Owned stream and fixed-size float/host conversion buffers. */
struct asig_portaudio_state
{
    asig_server *server;
    asig_portaudio_config config;
    PaStream *stream;
    asig_sample *input;
    float *output;
    int frames;
    int channels;
    double sample_rate;
    int planar;
    int *input_selectors;
    int *output_selectors;
    asig_backend_atomic stop_requested;
    asig_backend_atomic failed;
};

PaError asig_portaudio_acquire(void)
{
    PaError error = paNoError;
    asig_backend_lock(&portaudio_mutex);
    if (portaudio_references == UINT_MAX)
    {
        error = paInsufficientMemory;
    }
    else
    {
        error = Pa_Initialize();
        if (error == paNoError)
        {
            portaudio_references++;
        }
    }

    asig_backend_unlock(&portaudio_mutex);

    return error;
}

PaError asig_portaudio_release(void)
{
    PaError error = paNotInitialized;
    asig_backend_lock(&portaudio_mutex);
    if (portaudio_references)
    {
        error = Pa_Terminate();
        portaudio_references--;
    }

    asig_backend_unlock(&portaudio_mutex);

    return error;
}

int asig_portaudio_version(void)
{
    return Pa_GetVersion();
}

const char *asig_portaudio_version_text(void)
{
    return Pa_GetVersionText();
}

int asig_portaudio_device_count(void)
{
    return Pa_GetDeviceCount();
}

int asig_portaudio_host_count(void)
{
    return Pa_GetHostApiCount();
}

int asig_portaudio_default_host(void)
{
    return Pa_GetDefaultHostApi();
}

int asig_portaudio_default_input(void)
{
    return Pa_GetDefaultInputDevice();
}

int asig_portaudio_default_output(void)
{
    return Pa_GetDefaultOutputDevice();
}

const PaDeviceInfo *asig_portaudio_device_info(int device)
{
    return Pa_GetDeviceInfo(device);
}

const PaHostApiInfo *asig_portaudio_host_info(int host)
{
    return Pa_GetHostApiInfo(host);
}

const char *asig_portaudio_error_text(PaError error)
{
    return Pa_GetErrorText(error);
}

int asig_portaudio_has_asio(void)
{
#if ASIG_PORTAUDIO_ASIO
    return 1;
#else
    return 0;
#endif // ASIG_PORTAUDIO_ASIO
}

int asig_portaudio_is_callback_thread(const asig_portaudio *self)
{
    return self && self->state && portaudio_processing == self;
}

PaError asig_portaudio_asio_buffer_sizes(int device, long *minimum, long *maximum, long *preferred, long *granularity)
{
    if (!minimum || !maximum || !preferred || !granularity)
    {
        return paBadBufferPtr;
    }

#if ASIG_PORTAUDIO_ASIO
    return PaAsio_GetAvailableBufferSizes(device, minimum, maximum, preferred, granularity);
#else
    (void)device;

    return paIncompatibleHostApiSpecificStreamInfo;
#endif // ASIG_PORTAUDIO_ASIO
}

PaError asig_portaudio_asio_channel_name(int device, int input, int channel, const char **name)
{
    if (!name || channel < 0)
    {
        return paInvalidChannelCount;
    }

#if ASIG_PORTAUDIO_ASIO
    const char *value = NULL;
    PaError error = input ? PaAsio_GetInputChannelName(device, channel, &value) :
        PaAsio_GetOutputChannelName(device, channel, &value);
    if (error == paNoError)
    {
        *name = value;
    }

    return error;
#else
    (void)device;
    (void)input;

    return paIncompatibleHostApiSpecificStreamInfo;
#endif // ASIG_PORTAUDIO_ASIO
}

static int asig_portaudio_process(
    const void *input,
    void *output,
    unsigned long frames,
    const PaStreamCallbackTimeInfo *time_info,
    PaStreamCallbackFlags flags,
    void *object
)
{
    asig_portaudio *self = object;
    asig_portaudio_state *state = self->state;
    asig_portaudio_config *config = &state->config;
    int input_channels = config->input_channels + config->input_offset;
    int output_channels = state->channels + config->output_offset;
    unsigned long frame;
    int channel;
    (void)time_info;
    (void)flags;
    if (state->planar)
    {
        float **buffers = output;
        for (channel = 0; channel < output_channels; channel++)
        {
            memset(buffers[channel], 0, frames * sizeof(float));
        }
    }
    else
    {
        memset(output, 0, (size_t)frames * output_channels * sizeof(float));
    }

    if (frames != (unsigned long)state->frames)
    {
        asig_backend_atomic_store(&state->failed, 1);

        return paAbort;
    }

    if (asig_backend_atomic_load(&state->stop_requested))
    {
        return paComplete;
    }

    for (frame = 0; frame < frames; frame++)
    {
        for (channel = 0; channel < config->input_channels; channel++)
        {
            float sample = 0;
            if (input)
            {
                if (state->planar)
                {
                    const float *const *buffers = input;
                    sample = buffers[channel + config->input_offset][frame];
                }
                else
                {
                    const float *buffer = input;
                    sample = buffer[frame * input_channels + channel + config->input_offset];
                }
            }

            state->input[frame * config->input_channels + channel] = (asig_sample)sample;
        }
    }

    portaudio_processing = self;
    if (config->render)
    {
        config->render(config->context, state->input, state->output);
    }
    else
    {
        asig_server_process(state->server, state->output, NULL, NULL);
    }

    portaudio_processing = NULL;
    for (frame = 0; frame < frames; frame++)
    {
        for (channel = 0; channel < state->channels; channel++)
        {
            float sample = state->output[frame * state->channels + channel];
            if (state->planar)
            {
                float **buffers = output;
                buffers[channel + config->output_offset][frame] = sample;
            }
            else
            {
                float *buffer = output;
                buffer[frame * output_channels + channel + config->output_offset] = sample;
            }
        }
    }

    return asig_backend_atomic_load(&state->stop_requested) ? paComplete : paContinue;
}

asig_status asig_portaudio_open(asig_portaudio *self, asig_server *server, const asig_portaudio_config *config)
{
    asig_portaudio_state *state;
    asig_portaudio_config resolved;
    PaStreamParameters input = {0};
    PaStreamParameters output = {0};
    asig_status result = ASIG_IO_ERROR;
    int channels;
    const PaDeviceInfo *output_info;
    const PaDeviceInfo *input_info = NULL;
    const PaHostApiInfo *host;
#if ASIG_PORTAUDIO_ASIO
    PaAsioStreamInfo asio_input = {sizeof(PaAsioStreamInfo), paASIO, 1, paAsioUseChannelSelectors, NULL};
    PaAsioStreamInfo asio_output = {sizeof(PaAsioStreamInfo), paASIO, 1, paAsioUseChannelSelectors, NULL};
#endif // ASIG_PORTAUDIO_ASIO
    if (!self || self->state || !server || !server->mix_buffer || server->stream_count || !config ||
        config->input_device < -1 || config->output_device < -1 || config->input_channels < 0 ||
        config->input_offset < 0 || config->output_offset < 0 || server->buffer_size <= 0 || server->nchnls <= 0 ||
        config->input_channels > INT_MAX - config->input_offset || server->nchnls > INT_MAX - config->output_offset)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (asig_portaudio_acquire() != paNoError)
    {
        return ASIG_IO_ERROR;
    }

    resolved = *config;
    resolved.output_device = config->output_device < 0 ? Pa_GetDefaultOutputDevice() : config->output_device;
    resolved.input_device = config->input_device < 0 ? Pa_GetDefaultInputDevice() : config->input_device;
    if (config->required_host)
    {
        const PaHostApiInfo *required = NULL;
        for (int index = 0; index < Pa_GetHostApiCount(); index++)
        {
            const PaHostApiInfo *candidate = Pa_GetHostApiInfo(index);
            if (candidate && candidate->type == config->required_host)
            {
                required = candidate;
                break;
            }
        }

        if (!required)
        {
            goto release;
        }

        if (config->input_device == -1)
        {
            resolved.input_device = required->defaultInputDevice;
        }

        if (config->output_device == -1)
        {
            resolved.output_device = required->defaultOutputDevice;
        }
    }

    output_info = Pa_GetDeviceInfo(resolved.output_device);
    host = output_info ? Pa_GetHostApiInfo(output_info->hostApi) : NULL;
    if (!output_info || !host || output_info->maxOutputChannels <= 0)
    {
        goto release;
    }

    if (config->required_host && host->type != config->required_host)
    {
        result = ASIG_INVALID_ARGUMENT;
        goto release;
    }

    if ((config->input_selectors || config->output_selectors) &&
        (host->type != paASIO || !asig_portaudio_has_asio() ||
         (config->input_selectors && config->input_offset) ||
         (config->output_selectors && config->output_offset)))
    {
        result = ASIG_INVALID_ARGUMENT;
        goto release;
    }

    if (host->type == paALSA && config->prefer_alsa_device_zero && !config->required_host &&
        config->input_device == -1 && config->output_device == -1)
    {
        resolved.input_device = resolved.output_device = 0;
        output_info = Pa_GetDeviceInfo(0);
        host = output_info ? Pa_GetHostApiInfo(output_info->hostApi) : NULL;
        if (!output_info || !host || output_info->maxOutputChannels <= 0)
        {
            goto release;
        }
    }

    channels = server->nchnls;
    if (channels + resolved.output_offset > output_info->maxOutputChannels)
    {
        if (!config->clamp_channels || host->type == paASIO)
        {
            result = ASIG_INVALID_ARGUMENT;
            goto release;
        }

        channels = output_info->maxOutputChannels;
        resolved.output_offset = 0;
    }

    if (resolved.input_channels)
    {
        input_info = Pa_GetDeviceInfo(resolved.input_device);
        if (!input_info || input_info->maxInputChannels <= 0)
        {
            goto release;
        }

        if (input_info->hostApi != output_info->hostApi ||
            (host->type == paASIO && resolved.input_device != resolved.output_device))
        {
            result = ASIG_INVALID_ARGUMENT;
            goto release;
        }

        if (resolved.input_channels + resolved.input_offset > input_info->maxInputChannels)
        {
            if (!config->clamp_channels || host->type == paASIO)
            {
                result = ASIG_INVALID_ARGUMENT;
                goto release;
            }

            resolved.input_channels = input_info->maxInputChannels;
            resolved.input_offset = 0;
        }
    }

    if ((size_t)server->buffer_size > SIZE_MAX / channels / sizeof(float) ||
        (resolved.input_channels &&
         (size_t)server->buffer_size > SIZE_MAX / resolved.input_channels / sizeof(asig_sample)))
    {
        result = ASIG_INVALID_ARGUMENT;
        goto release;
    }

    state = calloc(1, sizeof(*state));
    if (!state)
    {
        result = ASIG_OUT_OF_MEMORY;
        goto release;
    }

    self->state = state;
    state->server = server;
    state->config = resolved;
    if (!resolved.input_channels)
    {
        state->config.input_selectors = NULL;
    }

    state->frames = server->buffer_size;
    state->sample_rate = server->sampling_rate;
    state->channels = channels;
    state->planar = host->type == paASIO;
    asig_backend_atomic_init(&state->stop_requested, 0);
    asig_backend_atomic_init(&state->failed, 0);
    state->output = calloc((size_t)state->frames * channels, sizeof(float));
    if (resolved.input_channels)
    {
        state->input = calloc((size_t)state->frames * resolved.input_channels, sizeof(asig_sample));
    }

    if (!state->output || (resolved.input_channels && !state->input))
    {
        result = ASIG_OUT_OF_MEMORY;
        goto fail;
    }

    output.device = resolved.output_device;
    output.channelCount = channels + resolved.output_offset;
    output.sampleFormat = paFloat32 | (state->planar ? paNonInterleaved : 0);
    output.suggestedLatency = output_info->defaultLowOutputLatency;
    input.device = resolved.input_device;
    input.channelCount = resolved.input_channels + resolved.input_offset;
    input.sampleFormat = output.sampleFormat;
    input.suggestedLatency = input_info ? input_info->defaultLowInputLatency : 0;
#if ASIG_PORTAUDIO_ASIO
    for (int direction = 0; direction < 2; direction++)
    {
        const int *selectors = direction ? config->output_selectors : config->input_selectors;
        int count = direction ? channels : resolved.input_channels;
        if (!selectors || !count)
        {
            continue;
        }

        int maximum = direction ? output_info->maxOutputChannels : input_info->maxInputChannels;
        int **owned = direction ? &state->output_selectors : &state->input_selectors;
        *owned = malloc((size_t)count * sizeof(int));
        if (!*owned)
        {
            result = ASIG_OUT_OF_MEMORY;
            goto fail;
        }

        for (int index = 0; index < count; index++)
        {
            if (selectors[index] < 0 || selectors[index] >= maximum)
            {
                result = ASIG_INVALID_ARGUMENT;
                goto fail;
            }

            for (int previous = 0; previous < index; previous++)
            {
                if (selectors[previous] == selectors[index])
                {
                    result = ASIG_INVALID_ARGUMENT;
                    goto fail;
                }
            }

            (*owned)[index] = selectors[index];
        }

        PaAsioStreamInfo *info = direction ? &asio_output : &asio_input;
        info->channelSelectors = *owned;
        if (direction)
        {
            output.hostApiSpecificStreamInfo = info;
            state->config.output_selectors = *owned;
        }
        else
        {
            input.hostApiSpecificStreamInfo = info;
            state->config.input_selectors = *owned;
        }
    }
#endif // ASIG_PORTAUDIO_ASIO

    if (Pa_IsFormatSupported(resolved.input_channels ? &input : NULL, &output, state->sample_rate) != paNoError)
    {
        result = ASIG_UNSUPPORTED_FORMAT;
        goto fail;
    }

    if (Pa_OpenStream(
        &state->stream,
        resolved.input_channels ? &input : NULL,
        &output,
        state->sample_rate,
        (unsigned long)state->frames,
        paNoFlag,
        asig_portaudio_process,
        self
    ) != paNoError)
    {
        result = ASIG_IO_ERROR;
        goto fail;
    }

    const PaStreamInfo *stream_info = Pa_GetStreamInfo(state->stream);
    if (!stream_info || stream_info->sampleRate != state->sample_rate)
    {
        result = ASIG_UNSUPPORTED_FORMAT;
        goto fail;
    }

    result = asig_server_configure(server, state->sample_rate, state->frames, channels);
    if (result != ASIG_OK)
    {
        goto fail;
    }

    return ASIG_OK;

fail:
    asig_portaudio_close(self);

    return result;

release:
    asig_portaudio_release();

    return result;
}

asig_status asig_portaudio_get_config(const asig_portaudio *self, asig_portaudio_config *config)
{
    if (!self || !self->state || !config)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    *config = self->state->config;

    return ASIG_OK;
}

asig_status asig_portaudio_activate(asig_portaudio *self)
{
    if (!self || !self->state || portaudio_processing == self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_portaudio_state *state = self->state;
    if (state->server->buffer_size != state->frames || state->server->nchnls != state->channels ||
        state->server->sampling_rate != state->sample_rate)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (asig_backend_atomic_load(&state->failed))
    {
        return ASIG_IO_ERROR;
    }

    if (Pa_IsStreamStopped(state->stream) == 0 && Pa_AbortStream(state->stream) != paNoError)
    {
        return ASIG_IO_ERROR;
    }

    asig_backend_atomic_store(&state->stop_requested, 0);

    return Pa_StartStream(state->stream) == paNoError ? ASIG_OK : ASIG_IO_ERROR;
}

asig_status asig_portaudio_deactivate(asig_portaudio *self)
{
    if (!self || !self->state)
    {
        return ASIG_OK;
    }

    asig_backend_atomic_store(&self->state->stop_requested, 1);
    if (portaudio_processing == self)
    {
        return ASIG_OK;
    }

    PaError status = Pa_IsStreamStopped(self->state->stream);
    if (status < 0)
    {
        return ASIG_IO_ERROR;
    }

    return status || Pa_AbortStream(self->state->stream) == paNoError ? ASIG_OK : ASIG_IO_ERROR;
}

asig_status asig_portaudio_close(asig_portaudio *self)
{
    asig_status result = ASIG_OK;
    if (!self || !self->state)
    {
        return ASIG_OK;
    }

    if (portaudio_processing == self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_portaudio_state *state = self->state;
    if (state->stream)
    {
        result = asig_portaudio_deactivate(self);
        if (Pa_CloseStream(state->stream) != paNoError)
        {
            result = ASIG_IO_ERROR;
        }
    }

    free(state->input);
    free(state->output);
    free(state->input_selectors);
    free(state->output_selectors);
    free(state);
    self->state = NULL;
    if (asig_portaudio_release() != paNoError)
    {
        result = ASIG_IO_ERROR;
    }

    return result;
}
