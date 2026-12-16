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

/* Deterministic PortAudio host simulation; exercises the native implementation without audio hardware. */
#include "portaudio_backend.h"
#include "sine.h"

#if ASIG_PORTAUDIO_ASIO

#include <pa_asio.h>

#endif // ASIG_PORTAUDIO_ASIO

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Simulated callback stream; all fields use the native test naming convention. */
typedef struct
{
    PaStreamCallback *callback;
    void *object;
    int active;
    PaStreamParameters input;
    PaStreamParameters output;
    int input_selectors[2];
    int output_selectors[2];
} fake_audio_stream;

/* Host selection/capacity returned by the simulated vendor API. */
static PaHostApiInfo host = {1, paALSA, "test", 2, 0, 0};
/* Simulated devices expose two capture and playback channels. */
static PaDeviceInfo devices[2] = {
    {2, "first", 0, 2, 2, .01, .01, .1, .1, 48000},
    {2, "second", 0, 2, 2, .01, .01, .1, .1, 48000}
};
/* Last opened stream for direct callback injection. */
static fake_audio_stream *last_stream;
/* Vendor initialization/handle counters and failure controls. */
static int leases, handles, fail_init, fail_open, fail_start, default_device;
/* Format/rate failures must be rejected before the DSP graph can use a different clock. */
static int fail_format, wrong_rate;

#if ASIG_PORTAUDIO_ASIO
PaError PaAsio_GetAvailableBufferSizes(PaDeviceIndex device, long *minimum, long *maximum, long *preferred, long *step)
{
    (void)device;
    *minimum = 8;
    *maximum = 512;
    *preferred = 64;
    *step = -1;

    return paNoError;
}

PaError PaAsio_GetInputChannelName(PaDeviceIndex device, int channel, const char **name)
{
    (void)device;
    (void)channel;
    *name = "capture";

    return paNoError;
}

PaError PaAsio_GetOutputChannelName(PaDeviceIndex device, int channel, const char **name)
{
    (void)device;
    (void)channel;
    *name = "playback";

    return paNoError;
}
#endif // ASIG_PORTAUDIO_ASIO

/* Vendor entry points called by the separately compiled backend; keep their external linkage. */
PaError Pa_Initialize(void)
{
    if (fail_init)
    {
        return paUnanticipatedHostError;
    }

    leases++;

    return paNoError;
}

PaError Pa_Terminate(void)
{
    assert(leases > 0);
    leases--;

    return paNoError;
}

int Pa_GetVersion(void)
{
    return 19;
}

const char *Pa_GetVersionText(void)
{
    return "fake PortAudio";
}

const char *Pa_GetErrorText(PaError error)
{
    (void)error;

    return "simulated failure";
}

PaDeviceIndex Pa_GetDeviceCount(void)
{
    return leases ? 2 : paNotInitialized;
}

PaHostApiIndex Pa_GetHostApiCount(void)
{
    return leases ? 1 : paNotInitialized;
}

PaHostApiIndex Pa_GetDefaultHostApi(void)
{
    return 0;
}

PaDeviceIndex Pa_GetDefaultInputDevice(void)
{
    return default_device;
}

PaDeviceIndex Pa_GetDefaultOutputDevice(void)
{
    return default_device;
}

const PaDeviceInfo *Pa_GetDeviceInfo(PaDeviceIndex device)
{
    return device >= 0 && device < 2 ? &devices[device] : NULL;
}

const PaHostApiInfo *Pa_GetHostApiInfo(PaHostApiIndex index)
{
    return index == 0 ? &host : NULL;
}

PaError Pa_OpenStream(
    PaStream **stream,
    const PaStreamParameters *input,
    const PaStreamParameters *output,
    double rate,
    unsigned long frames,
    PaStreamFlags flags,
    PaStreamCallback *callback,
    void *object
)
{
    (void)flags;
    assert(rate > 0 && frames > 0);
    if (fail_open)
    {
        return paDeviceUnavailable;
    }

    last_stream = calloc(1, sizeof(*last_stream));
    assert(last_stream);
    last_stream->callback = callback;
    last_stream->object = object;
    last_stream->output = *output;
    if (input)
    {
        last_stream->input = *input;
    }

#if ASIG_PORTAUDIO_ASIO
    for (int direction = 0; direction < 2; direction++)
    {
        const PaStreamParameters *parameters = direction ? output : input;
        if (parameters && parameters->hostApiSpecificStreamInfo)
        {
            const PaAsioStreamInfo *info = parameters->hostApiSpecificStreamInfo;
            assert(info->size == sizeof(*info) && info->version == 1 && info->hostApiType == paASIO);
            assert(info->flags == paAsioUseChannelSelectors && parameters->channelCount <= 2);
            int *selectors = direction ? last_stream->output_selectors : last_stream->input_selectors;
            memcpy(selectors, info->channelSelectors, (size_t)parameters->channelCount * sizeof(int));
        }
    }
#endif // ASIG_PORTAUDIO_ASIO

    *stream = (PaStream *)last_stream;
    handles++;

    return paNoError;
}

PaError Pa_IsFormatSupported(const PaStreamParameters *input, const PaStreamParameters *output, double rate)
{
    (void)input;
    (void)output;
    (void)rate;

    return fail_format ? paInvalidSampleRate : paNoError;
}

const PaStreamInfo *Pa_GetStreamInfo(PaStream *stream)
{
    (void)stream;
    static PaStreamInfo info = {1, .01, .01, 48000};
    info.sampleRate = wrong_rate ? 44100 : 48000;

    return &info;
}

PaError Pa_StartStream(PaStream *stream)
{
    if (fail_start)
    {
        return paUnanticipatedHostError;
    }

    ((fake_audio_stream *)stream)->active = 1;

    return paNoError;
}

PaError Pa_AbortStream(PaStream *stream)
{
    ((fake_audio_stream *)stream)->active = 0;

    return paNoError;
}

PaError Pa_CloseStream(PaStream *stream)
{
    free(stream);
    handles--;
    last_stream = NULL;

    return paNoError;
}

PaError Pa_IsStreamStopped(PaStream *stream)
{
    return !((fake_audio_stream *)stream)->active;
}

/* Host renderer context for offset and callback-stop checks. */
typedef struct
{
    asig_portaudio *driver;
    int calls;
    int stop;
} render_state;

static void render(void *context, const asig_sample *input, float *output)
{
    render_state *state = context;
    state->calls++;
    for (int index = 0; index < 4; index++)
    {
        output[index] = (float)(input[index] * 2);
    }

    if (state->stop)
    {
        assert(asig_portaudio_deactivate(state->driver) == ASIG_OK);
        assert(asig_portaudio_close(state->driver) == ASIG_INVALID_ARGUMENT);
    }
}

static int inject(const void *input, void *output, unsigned long frames)
{
    int result = last_stream->callback(input, output, frames, NULL, 0, last_stream->object);
    if (result != paContinue)
    {
        last_stream->active = 0;
    }

    return result;
}

static void conversion(int planar)
{
    asig_server server = {0};
    asig_portaudio driver = {0};
    render_state state = {&driver, 0, 0};
    asig_portaudio_config config = {0};
    host.type = planar ? paASIO : paALSA;
    config.input_device = config.output_device = -1;
    config.input_channels = 1;
    config.input_offset = config.output_offset = 1;
    config.render = render;
    config.context = &state;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 4, 1) == ASIG_OK);
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_OK);
    assert(!!(last_stream->output.sampleFormat & paNonInterleaved) == planar);
    assert(asig_portaudio_activate(&driver) == ASIG_OK);
    float input[8] = {9, .25, 9, -.5, 9, .75, 9, -1};
    float first[4] = {9, 9, 9, 9};
    float second[4] = {.25, -.5, .75, -1};
    const float *input_planes[2] = {first, second};
    float output[8];
    float left[4];
    float right[4];
    float *output_planes[2] = {left, right};
    int result = inject(
        planar ? (void *)input_planes : (void *)input,
        planar ? (void *)output_planes : output,
        4
    );
    assert(result == paContinue);
    for (int index = 0; index < 4; index++)
    {
        assert((planar ? left[index] : output[index * 2]) == 0);
        assert((planar ? right[index] : output[index * 2 + 1]) == second[index] * 2);
    }

    assert(inject(NULL, planar ? (void *)output_planes : output, 4) == paContinue);
    for (int index = 0; index < 4; index++)
    {
        assert((planar ? right[index] : output[index * 2 + 1]) == 0);
    }

    state.stop = 1;
    assert(inject(NULL, planar ? (void *)output_planes : output, 4) == paComplete);
    assert(state.calls == 3);
    state.stop = 0;
    assert(asig_portaudio_activate(&driver) == ASIG_OK);
    assert(asig_portaudio_deactivate(&driver) == ASIG_OK);
    assert(asig_portaudio_close(&driver) == ASIG_OK);
    assert(asig_portaudio_close(&driver) == ASIG_OK);
    assert(handles == 0 && leases == 0);
    asig_server_destroy(&server);
}

int main(void)
{
    asig_server server = {0};
    asig_portaudio driver = {0};
    asig_portaudio_config config = {0};
    asig_sine sine = {0};
    config.input_device = config.output_device = -1;
    assert(asig_portaudio_close(NULL) == ASIG_OK);
    assert(asig_portaudio_activate(&driver) == ASIG_INVALID_ARGUMENT);
    assert(asig_portaudio_release() == paNotInitialized);
    assert(asig_portaudio_version() == 19);
    assert(strstr(asig_portaudio_version_text(), "PortAudio"));
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 8, 2) == ASIG_OK);
    fail_init = 1;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_IO_ERROR);
    fail_init = 0;
    default_device = -1;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_IO_ERROR);
    default_device = 0;
    fail_open = 1;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_IO_ERROR);
    assert(!driver.state && !leases && !handles);
    fail_open = 0;
    fail_format = 1;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_UNSUPPORTED_FORMAT);
    assert(!driver.state && !leases && !handles);
    fail_format = 0;
    wrong_rate = 1;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_UNSUPPORTED_FORMAT);
    assert(!driver.state && !leases && !handles);
    wrong_rate = 0;
    config.required_host = paASIO;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_IO_ERROR);
    assert(!leases && !handles);
    config.required_host = 0;
    host.type = paASIO;
    config.input_channels = 1;
    config.input_device = 1;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    config.input_channels = 0;
    config.input_device = -1;
#if ASIG_PORTAUDIO_ASIO
    int selectors[] = {1, 0};
    config.output_selectors = selectors;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_OK);
    assert(last_stream->output.channelCount == 2);
    assert(last_stream->output_selectors[0] == 1 && last_stream->output_selectors[1] == 0);
    selectors[0] = 0;
    asig_portaudio_config copied;
    assert(asig_portaudio_get_config(&driver, &copied) == ASIG_OK && copied.output_selectors[0] == 1);
    assert(asig_portaudio_close(&driver) == ASIG_OK);
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    selectors[0] = 2;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    config.output_selectors = NULL;
#endif // ASIG_PORTAUDIO_ASIO

    devices[0].maxOutputChannels = 1;
    config.clamp_channels = 1;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    config.clamp_channels = 0;
    host.type = paALSA;
    devices[0].maxOutputChannels = 1;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    config.clamp_channels = 1;
    assert(asig_portaudio_open(&driver, &server, &config) == ASIG_OK);
    assert(server.nchnls == 1);
    assert(asig_portaudio_acquire() == paNoError);
    assert(asig_portaudio_release() == paNoError && leases == 1);
    fail_start = 1;
    assert(asig_portaudio_activate(&driver) == ASIG_IO_ERROR);
    fail_start = 0;
    assert(asig_sine_init_from_server(&sine, &server, NULL) == ASIG_OK);
    asig_sine_set_mul(&sine, .1);
    asig_sine_out(&sine, 0);
    assert(asig_server_add(&server, asig_sine_get_stream(&sine)) == ASIG_OK);
    assert(asig_portaudio_activate(&driver) == ASIG_OK);
    float output[16];
    assert(inject(NULL, output, 8) == paContinue);
    assert(server.elapsed_samples == 8);
    assert(inject(NULL, output, 9) == paAbort);
    assert(asig_portaudio_activate(&driver) == ASIG_IO_ERROR);
    assert(asig_portaudio_close(&driver) == ASIG_OK);
    asig_sine_destroy(&sine);
    asig_server_destroy(&server);
    devices[0].maxOutputChannels = 2;
    conversion(0);
    conversion(1);
    assert(leases == 0 && handles == 0);

    return 0;
}
