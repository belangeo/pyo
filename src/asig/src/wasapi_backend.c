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

/* Use the SDK's C COM interfaces on both MSVC and MinGW. */
#ifndef COBJMACROS
#define COBJMACROS
#endif // COBJMACROS

#include "wasapi_backend.h"

#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Local SDK identifiers avoid requiring recent Core Audio GUID definitions in MinGW's uuid library. */
static const GUID enumerator_class = {0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}};
/* IMMDeviceEnumerator interface identifier. */
static const GUID enumerator_id = {0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}};
/* IMMEndpoint direction-query interface identifier. */
static const GUID endpoint_id = {0x1be09788, 0x6894, 0x4089, {0x85, 0x86, 0x9a, 0x2a, 0x6c, 0x26, 0x5a, 0xc5}};
/* IAudioClient interface identifier. */
static const GUID client_id = {0x1cb9ad4c, 0xdbfa, 0x4c32, {0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2}};
/* IAudioClient3 interface identifier. */
static const GUID client3_id = {0x7ed4ee07, 0x8e67, 0x4cd4, {0x8c, 0x1a, 0x2b, 0x7a, 0x59, 0x87, 0xad, 0x42}};
/* IAudioRenderClient interface identifier. */
static const GUID render_id = {0xf294acfc, 0x3146, 0x4483, {0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2}};
/* IAudioCaptureClient interface identifier. */
static const GUID capture_id = {0xc8adbd64, 0xe71e, 0x48a0, {0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17}};
/* Standard integer PCM subtype, with Data1 changed to 3 for IEEE float. */
static const GUID pcm_subtype = {1, 0, 0x0010, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};

/* Commands serialized by the host and executed by the COM-owning worker. */
typedef enum
{
    WASAPI_ACTIVATE,
    WASAPI_DEACTIVATE,
    WASAPI_CLOSE
} wasapi_command;

/* One endpoint's COM client, event, negotiated wire format, and scheduling period. */
typedef struct
{
    IMMDevice *device;
    IAudioClient *client;
    HANDLE event;
    WAVEFORMATEXTENSIBLE format;
    UINT32 buffer_frames;
    UINT32 period_frames;
    int low_latency_shared;
} wasapi_endpoint;

/* Fixed renderer dimensions and worker-owned device resources; control flags use Windows atomics. */
struct asig_wasapi_state
{
    asig_server *server;
    asig_allocator allocator;
    asig_wasapi_config config;
    wchar_t *output_device;
    wchar_t *input_device;
    IMMDeviceEnumerator *enumerator;
    wasapi_endpoint playback;
    wasapi_endpoint capture;
    IAudioRenderClient *render_client;
    IAudioCaptureClient *capture_client;
    HANDLE thread;
    HANDLE command_event;
    HANDLE completion_event;
    DWORD thread_id;
    volatile LONG command;
    volatile LONG active;
    volatile LONG failed;
    volatile LONG closing;
    volatile LONG error;
    volatile LONG stop_requested;
    asig_status result;
    int frames;
    int channels;
    unsigned int sample_rate;
    float *output;
    size_t output_position;
    asig_sample *input;
    asig_sample *capture_ring;
    size_t capture_capacity;
    size_t capture_head;
    size_t capture_count;
};

static LONG atomic_read(volatile LONG *value)
{
    return InterlockedCompareExchange(value, 0, 0);
}

static asig_status windows_status(HRESULT error)
{
    if (error == E_OUTOFMEMORY)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    if (error == AUDCLNT_E_UNSUPPORTED_FORMAT)
    {
        return ASIG_UNSUPPORTED_FORMAT;
    }

    return SUCCEEDED(error) ? ASIG_OK : ASIG_IO_ERROR;
}

static wchar_t *wide_path(const char *text, const asig_allocator *allocator)
{
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    if (count <= 0)
    {
        return NULL;
    }

    wchar_t *wide = allocator->alloc(allocator->context, (size_t)count * sizeof(*wide));
    if (wide)
    {
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, count);
    }

    return wide;
}

static char *utf8_text(const wchar_t *wide)
{
    int count = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    char *text = count > 0 ? malloc((size_t)count) : NULL;
    if (text)
    {
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, count, NULL, NULL);
    }

    return text;
}

static HRESULT create_enumerator(IMMDeviceEnumerator **enumerator)
{
    return CoCreateInstance(&enumerator_class, NULL, CLSCTX_ALL, &enumerator_id, (void **)enumerator);
}

static void initialize_format(wasapi_endpoint *endpoint, unsigned int rate, int channels, int bits, int valid_bits)
{
    WAVEFORMATEXTENSIBLE *format = &endpoint->format;
    memset(format, 0, sizeof(*format));
    format->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    format->Format.nChannels = (WORD)channels;
    format->Format.nSamplesPerSec = rate;
    format->Format.wBitsPerSample = (WORD)bits;
    format->Format.nBlockAlign = (WORD)(channels * bits / 8);
    format->Format.nAvgBytesPerSec = rate * format->Format.nBlockAlign;
    format->Format.cbSize = sizeof(*format) - sizeof(format->Format);
    format->Samples.wValidBitsPerSample = (WORD)(valid_bits ? valid_bits : bits);
    format->SubFormat = pcm_subtype;
    if (!valid_bits)
    {
        format->SubFormat.Data1 = WAVE_FORMAT_IEEE_FLOAT;
    }

    if (channels == 1)
    {
        format->dwChannelMask = SPEAKER_FRONT_CENTER;
    }
    else if (channels == 2)
    {
        format->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    }

    WAVEFORMATEX *mix = NULL;
    if (SUCCEEDED(IAudioClient_GetMixFormat(endpoint->client, &mix)))
    {
        if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mix->nChannels == channels &&
            mix->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
        {
            format->dwChannelMask = ((WAVEFORMATEXTENSIBLE *)mix)->dwChannelMask;
        }

        CoTaskMemFree(mix);
    }
}

static REFERENCE_TIME frames_to_time(UINT32 frames, unsigned int rate)
{
    return (REFERENCE_TIME)((10000000ULL * frames + rate / 2) / rate);
}

static HRESULT activate_client(wasapi_endpoint *endpoint)
{
    return IMMDevice_Activate(endpoint->device, &client_id, CLSCTX_ALL, NULL, (void **)&endpoint->client);
}

static HRESULT initialize_shared(asig_wasapi_state *state, wasapi_endpoint *endpoint)
{
    IAudioClient3 *client3 = NULL;
    HRESULT result = IAudioClient_QueryInterface(endpoint->client, &client3_id, (void **)&client3);
    if (SUCCEEDED(result))
    {
        UINT32 default_period, fundamental, minimum, maximum;
        result = IAudioClient3_GetSharedModeEnginePeriod(
            client3,
            &endpoint->format.Format,
            &default_period,
            &fundamental,
            &minimum,
            &maximum
        );
        if (SUCCEEDED(result) && fundamental && minimum <= maximum)
        {
            uint64_t requested = state->config.period_frames ? state->config.period_frames : minimum;
            if (requested < minimum)
            {
                requested = minimum;
            }

            requested = (requested + fundamental - 1) / fundamental * fundamental;
            if (requested <= maximum)
            {
                endpoint->period_frames = (UINT32)requested;
                result = IAudioClient3_InitializeSharedAudioStream(
                    client3,
                    AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                    endpoint->period_frames,
                    &endpoint->format.Format,
                    NULL
                );
                if (SUCCEEDED(result))
                {
                    endpoint->low_latency_shared = 1;
                }
            }
            else
            {
                result = AUDCLNT_E_INVALID_DEVICE_PERIOD;
            }
        }
        else if (SUCCEEDED(result))
        {
            result = E_FAIL;
        }

        IAudioClient3_Release(client3);
        if (SUCCEEDED(result))
        {
            return result;
        }
    }

    /* Failed Initialize calls can leave a client unusable; legacy fallback always uses a fresh client. */
    IAudioClient_Release(endpoint->client);
    endpoint->client = NULL;
    result = activate_client(endpoint);
    if (FAILED(result))
    {
        return result;
    }

    REFERENCE_TIME default_period = 0;
    result = IAudioClient_GetDevicePeriod(endpoint->client, &default_period, NULL);
    if (FAILED(result))
    {
        return result;
    }

    endpoint->period_frames = (UINT32)((default_period * state->sample_rate + 9999999) / 10000000);
    REFERENCE_TIME duration = frames_to_time(state->config.period_frames, state->sample_rate);

    return IAudioClient_Initialize(
        endpoint->client,
        AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        duration,
        0,
        &endpoint->format.Format,
        NULL
    );
}

static HRESULT initialize_exclusive(asig_wasapi_state *state, wasapi_endpoint *endpoint, int channels)
{
    /* Try native float first, followed by common lossless PCM containers at the exact renderer rate. */
    const int formats[][2] = {{32, 0}, {32, 24}, {32, 32}, {24, 24}, {16, 16}};
    HRESULT result = AUDCLNT_E_UNSUPPORTED_FORMAT;
    for (size_t index = 0; index < sizeof(formats) / sizeof(formats[0]); index++)
    {
        initialize_format(endpoint, state->sample_rate, channels, formats[index][0], formats[index][1]);
        result = IAudioClient_IsFormatSupported(
            endpoint->client,
            AUDCLNT_SHAREMODE_EXCLUSIVE,
            &endpoint->format.Format,
            NULL
        );
        if (result == AUDCLNT_E_UNSUPPORTED_FORMAT && channels <= 2 &&
            (!formats[index][1] || formats[index][0] == formats[index][1]))
        {
            /* Some native stereo drivers accept only the older WAVEFORMATEX spelling. */
            endpoint->format.Format.wFormatTag = formats[index][1] ? WAVE_FORMAT_PCM : WAVE_FORMAT_IEEE_FLOAT;
            endpoint->format.Format.cbSize = 0;
            result = IAudioClient_IsFormatSupported(
                endpoint->client,
                AUDCLNT_SHAREMODE_EXCLUSIVE,
                &endpoint->format.Format,
                NULL
            );
        }

        if (result == S_OK)
        {
            break;
        }

        if (result != AUDCLNT_E_UNSUPPORTED_FORMAT && result != S_FALSE)
        {
            return result;
        }
    }

    if (result != S_OK)
    {
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    }

    REFERENCE_TIME minimum = 0;
    result = IAudioClient_GetDevicePeriod(endpoint->client, NULL, &minimum);
    if (FAILED(result))
    {
        return result;
    }

    REFERENCE_TIME duration = frames_to_time(state->config.period_frames, state->sample_rate);
    if (duration < minimum)
    {
        duration = minimum;
    }

    result = IAudioClient_Initialize(
        endpoint->client,
        AUDCLNT_SHAREMODE_EXCLUSIVE,
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
        duration,
        duration,
        &endpoint->format.Format,
        NULL
    );
    if (result == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED)
    {
        UINT32 aligned = 0;
        result = IAudioClient_GetBufferSize(endpoint->client, &aligned);
        if (FAILED(result) || !aligned)
        {
            return FAILED(result) ? result : E_FAIL;
        }

        IAudioClient_Release(endpoint->client);
        endpoint->client = NULL;
        result = activate_client(endpoint);
        if (FAILED(result))
        {
            return result;
        }

        duration = frames_to_time(aligned, state->sample_rate);
        result = IAudioClient_Initialize(
            endpoint->client,
            AUDCLNT_SHAREMODE_EXCLUSIVE,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
            duration,
            duration,
            &endpoint->format.Format,
            NULL
        );
    }

    endpoint->period_frames = (UINT32)((duration * state->sample_rate + 5000000) / 10000000);

    return result;
}

static HRESULT open_endpoint(asig_wasapi_state *state, wasapi_endpoint *endpoint, int input)
{
    const wchar_t *id = input ? state->input_device : state->output_device;
    int channels = input ? state->config.input_channels + state->config.input_offset :
        state->channels + state->config.output_offset;
    HRESULT result;
    if (id)
    {
        result = IMMDeviceEnumerator_GetDevice(state->enumerator, id, &endpoint->device);
        if (SUCCEEDED(result))
        {
            IMMEndpoint *direction = NULL;
            EDataFlow flow = eAll;
            result = IMMDevice_QueryInterface(endpoint->device, &endpoint_id, (void **)&direction);
            if (SUCCEEDED(result))
            {
                result = IMMEndpoint_GetDataFlow(direction, &flow);
                IMMEndpoint_Release(direction);
                if (SUCCEEDED(result) && flow != (input ? eCapture : eRender))
                {
                    result = AUDCLNT_E_WRONG_ENDPOINT_TYPE;
                }
            }
        }
    }
    else
    {
        result = IMMDeviceEnumerator_GetDefaultAudioEndpoint(
            state->enumerator,
            input ? eCapture : eRender,
            eMultimedia,
            &endpoint->device
        );
    }

    if (FAILED(result))
    {
        return result;
    }

    result = activate_client(endpoint);
    if (FAILED(result))
    {
        return result;
    }

    initialize_format(endpoint, state->sample_rate, channels, 32, 0);
    result = state->config.mode == ASIG_WASAPI_SHARED ? initialize_shared(state, endpoint) :
        initialize_exclusive(state, endpoint, channels);
    if (FAILED(result))
    {
        return result;
    }

    result = IAudioClient_GetBufferSize(endpoint->client, &endpoint->buffer_frames);
    if (FAILED(result) || !endpoint->buffer_frames)
    {
        return FAILED(result) ? result : E_FAIL;
    }

    return IAudioClient_SetEventHandle(endpoint->client, endpoint->event);
}

static asig_sample decode_sample(const BYTE *data, const WAVEFORMATEXTENSIBLE *format)
{
    if (format->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT)
    {
        float value;
        memcpy(&value, data, sizeof(value));

        return (asig_sample)value;
    }

    unsigned int bytes = format->Format.wBitsPerSample / 8;
    unsigned int valid = format->Samples.wValidBitsPerSample;
    uint32_t word = 0;
    for (unsigned int index = 0; index < bytes; index++)
    {
        word |= (uint32_t)data[index] << (8 * index);
    }

    word >>= format->Format.wBitsPerSample - valid;
    int64_t value = word;
    if (word & ((uint32_t)1 << (valid - 1)))
    {
        value -= (int64_t)1 << valid;
    }

    return (asig_sample)((double)value / (double)((int64_t)1 << (valid - 1)));
}

static void encode_sample(BYTE *data, const WAVEFORMATEXTENSIBLE *format, float sample)
{
    if (format->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT)
    {
        memcpy(data, &sample, sizeof(sample));

        return;
    }

    unsigned int valid = format->Samples.wValidBitsPerSample;
    int64_t scale = (int64_t)1 << (valid - 1);
    int64_t value;
    if (!isfinite(sample))
    {
        value = 0;
    }
    else if (sample <= -1)
    {
        value = -scale;
    }
    else if (sample >= 1)
    {
        value = scale - 1;
    }
    else
    {
        value = (int64_t)floor((double)sample * (double)scale + 0.5);
    }

    uint32_t word = (uint32_t)value << (format->Format.wBitsPerSample - valid);
    for (unsigned int index = 0; index < format->Format.wBitsPerSample / 8; index++)
    {
        data[index] = (BYTE)(word >> (8 * index));
    }
}

static HRESULT capture_packets(asig_wasapi_state *state)
{
    if (!state->capture_client)
    {
        return S_OK;
    }

    UINT32 available;
    HRESULT result;
    while (SUCCEEDED(result = IAudioCaptureClient_GetNextPacketSize(state->capture_client, &available)) && available)
    {
        BYTE *data;
        UINT32 frames;
        DWORD flags;
        result = IAudioCaptureClient_GetBuffer(state->capture_client, &data, &frames, &flags, NULL, NULL);
        if (result == AUDCLNT_S_BUFFER_EMPTY)
        {
            return S_OK;
        }

        if (FAILED(result))
        {
            return result;
        }

        if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)
        {
            state->capture_head = state->capture_count = 0;
        }

        const WAVEFORMATEXTENSIBLE *format = &state->capture.format;
        for (UINT32 frame = 0; frame < frames; frame++)
        {
            for (int channel = 0; channel < state->config.input_channels; channel++)
            {
                size_t tail = (state->capture_head + state->capture_count) % state->capture_capacity;
                size_t offset = (size_t)frame * format->Format.nBlockAlign +
                    (size_t)(channel + state->config.input_offset) * format->Format.wBitsPerSample / 8;
                state->capture_ring[tail] = flags & AUDCLNT_BUFFERFLAGS_SILENT ? 0 :
                    decode_sample(data + offset, format);
                if (state->capture_count == state->capture_capacity)
                {
                    state->capture_head = (state->capture_head + 1) % state->capture_capacity;
                }
                else
                {
                    state->capture_count++;
                }
            }
        }

        result = IAudioCaptureClient_ReleaseBuffer(state->capture_client, frames);
        if (FAILED(result))
        {
            return result;
        }
    }

    return result;
}

static void render_block(asig_wasapi_state *state)
{
    size_t samples = (size_t)state->frames * state->config.input_channels;
    for (size_t index = 0; index < samples; index++)
    {
        state->input[index] = state->capture_count ? state->capture_ring[state->capture_head] : 0;
        if (state->capture_count)
        {
            state->capture_head = (state->capture_head + 1) % state->capture_capacity;
            state->capture_count--;
        }
    }

    if (state->config.hooks.render)
    {
        state->config.hooks.render(state->config.hooks.context, state->input, state->output);
    }
    else
    {
        asig_server_process(state->server, state->output, NULL, NULL);
    }

    state->output_position = 0;
}

static HRESULT render_frames(asig_wasapi_state *state, UINT32 frames)
{
    if (!frames)
    {
        return S_OK;
    }

    BYTE *data;
    HRESULT result = IAudioRenderClient_GetBuffer(state->render_client, frames, &data);
    if (FAILED(result))
    {
        return result;
    }

    const WAVEFORMATEXTENSIBLE *format = &state->playback.format;
    for (UINT32 frame = 0; frame < frames && !atomic_read(&state->stop_requested); frame++)
    {
        if (state->output_position == (size_t)state->frames)
        {
            render_block(state);
        }

        for (int channel = 0; channel < format->Format.nChannels; channel++)
        {
            float sample = channel < state->config.output_offset ? 0 :
                state->output[state->output_position * state->channels + channel - state->config.output_offset];
            size_t offset = (size_t)frame * format->Format.nBlockAlign +
                (size_t)channel * format->Format.wBitsPerSample / 8;
            encode_sample(data + offset, format, sample);
        }

        state->output_position++;
    }

    return IAudioRenderClient_ReleaseBuffer(
        state->render_client,
        frames,
        atomic_read(&state->stop_requested) ? AUDCLNT_BUFFERFLAGS_SILENT : 0
    );
}

static HRESULT stop_endpoints(asig_wasapi_state *state)
{
    HRESULT result = S_OK;
    wasapi_endpoint *endpoints[] = {&state->playback, &state->capture};
    InterlockedExchange(&state->active, 0);
    for (size_t index = 0; index < 2; index++)
    {
        IAudioClient *client = endpoints[index]->client;
        if (client)
        {
            HRESULT stopped = IAudioClient_Stop(client);
            HRESULT reset = IAudioClient_Reset(client);
            if (FAILED(stopped) || FAILED(reset))
            {
                result = FAILED(stopped) ? stopped : reset;
            }
        }
    }

    state->capture_head = state->capture_count = 0;
    state->output_position = (size_t)state->frames;

    return result;
}

static void device_failed(asig_wasapi_state *state, HRESULT error)
{
    InterlockedExchange(&state->error, error);
    stop_endpoints(state);
    if (!InterlockedExchange(&state->failed, 1) && !atomic_read(&state->closing) && state->config.hooks.unavailable)
    {
        state->config.hooks.unavailable(state->config.hooks.context);
    }
}

static HRESULT start_endpoints(asig_wasapi_state *state)
{
    if (atomic_read(&state->active))
    {
        return S_OK;
    }

    InterlockedExchange(&state->stop_requested, 0);
    HRESULT result = stop_endpoints(state);
    ResetEvent(state->playback.event);
    ResetEvent(state->capture.event);
    if (SUCCEEDED(result))
    {
        result = render_frames(state, state->playback.buffer_frames);
    }

    if (FAILED(result) || atomic_read(&state->stop_requested))
    {
        return result;
    }

    if (state->capture.client)
    {
        result = IAudioClient_Start(state->capture.client);
    }

    if (SUCCEEDED(result))
    {
        result = IAudioClient_Start(state->playback.client);
    }

    if (SUCCEEDED(result))
    {
        InterlockedExchange(&state->active, 1);
    }

    return result;
}

static void release_endpoints(asig_wasapi_state *state)
{
    if (state->capture_client)
    {
        IAudioCaptureClient_Release(state->capture_client);
    }

    if (state->render_client)
    {
        IAudioRenderClient_Release(state->render_client);
    }

    wasapi_endpoint *endpoints[] = {&state->playback, &state->capture};
    for (size_t index = 0; index < 2; index++)
    {
        if (endpoints[index]->client)
        {
            IAudioClient_Release(endpoints[index]->client);
        }

        if (endpoints[index]->device)
        {
            IMMDevice_Release(endpoints[index]->device);
        }
    }

    if (state->enumerator)
    {
        IMMDeviceEnumerator_Release(state->enumerator);
    }
}

static HRESULT initialize_devices(asig_wasapi_state *state)
{
    HRESULT result = create_enumerator(&state->enumerator);
    if (SUCCEEDED(result))
    {
        result = open_endpoint(state, &state->playback, 0);
    }

    if (SUCCEEDED(result))
    {
        result = IAudioClient_GetService(state->playback.client, &render_id, (void **)&state->render_client);
    }

    if (SUCCEEDED(result) && state->config.input_channels)
    {
        result = open_endpoint(state, &state->capture, 1);
        if (SUCCEEDED(result))
        {
            result = IAudioClient_GetService(state->capture.client, &capture_id, (void **)&state->capture_client);
        }
    }

    return result;
}

static DWORD WINAPI audio_worker(void *object)
{
    asig_wasapi *self = object;
    asig_wasapi_state *state = self->state;
    HRESULT initialized = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT result = FAILED(initialized) ? initialized : initialize_devices(state);
    state->result = windows_status(result);
    InterlockedExchange(&state->error, FAILED(result) ? result : 0);
    SetEvent(state->completion_event);
    HANDLE priority = NULL;
    if (SUCCEEDED(result))
    {
        DWORD task = 0;
        priority = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
        HANDLE events[] = {state->command_event, state->playback.event, state->capture.event};
        DWORD count = state->config.input_channels ? 3 : 2;
        int closing = 0;
        while (!closing)
        {
            DWORD event = WaitForMultipleObjects(count, events, FALSE, INFINITE);
            if (event == WAIT_OBJECT_0)
            {
                LONG command = atomic_read(&state->command);
                if (command == WASAPI_ACTIVATE)
                {
                    result = atomic_read(&state->failed) ? E_FAIL : start_endpoints(state);
                }
                else
                {
                    result = stop_endpoints(state);
                    closing = command == WASAPI_CLOSE;
                }

                if (FAILED(result))
                {
                    device_failed(state, result);
                }

                state->result = windows_status(result);
                SetEvent(state->completion_event);
            }
            else if (event == WAIT_FAILED)
            {
                device_failed(state, HRESULT_FROM_WIN32(GetLastError()));
                /* A failed wait cannot be retried safely; retain the command event for orderly close. */
                count = 1;
            }
            else if (atomic_read(&state->active))
            {
                result = capture_packets(state);
                if (SUCCEEDED(result) && event == WAIT_OBJECT_0 + 1)
                {
                    UINT32 padding = 0;
                    if (state->config.mode == ASIG_WASAPI_SHARED)
                    {
                        result = IAudioClient_GetCurrentPadding(state->playback.client, &padding);
                    }

                    if (SUCCEEDED(result))
                    {
                        result = padding <= state->playback.buffer_frames ?
                            render_frames(state, state->playback.buffer_frames - padding) : E_FAIL;
                    }
                }

                if (FAILED(result))
                {
                    device_failed(state, result);
                }
            }

            if (!closing && atomic_read(&state->stop_requested) && atomic_read(&state->active))
            {
                result = stop_endpoints(state);
                if (FAILED(result))
                {
                    device_failed(state, result);
                }
            }
        }
    }

    if (priority)
    {
        AvRevertMmThreadCharacteristics(priority);
    }

    release_endpoints(state);
    if (SUCCEEDED(initialized))
    {
        CoUninitialize();
    }

    return 0;
}

static void free_storage(asig_wasapi *self)
{
    asig_wasapi_state *state = self->state;
    HANDLE handles[] = {state->thread, state->command_event, state->completion_event,
        state->playback.event, state->capture.event};
    for (size_t index = 0; index < sizeof(handles) / sizeof(handles[0]); index++)
    {
        if (handles[index])
        {
            CloseHandle(handles[index]);
        }
    }

    void *buffers[] = {state->output, state->input, state->capture_ring, state->output_device, state->input_device};
    asig_allocator allocator = state->allocator;
    for (size_t index = 0; index < sizeof(buffers) / sizeof(buffers[0]); index++)
    {
        if (buffers[index])
        {
            allocator.free(allocator.context, buffers[index]);
        }
    }

    allocator.free(allocator.context, state);
    self->state = NULL;
}

asig_status asig_wasapi_open(asig_wasapi *self, asig_server *server, const asig_wasapi_config *config)
{
    if (!self || self->state || !server || !config || !asig_allocator_is_valid(&server->allocator) ||
        !server->mix_buffer || server->buffer_size <= 0 || server->nchnls <= 0 || server->nchnls > 32 ||
        !asig_sample_rate_is_valid(server->sampling_rate) || server->sampling_rate > INT_MAX / 128 ||
        floor(server->sampling_rate) != server->sampling_rate || config->input_channels < 0 ||
        config->input_channels > 32 || config->input_offset < 0 || config->output_offset < 0 ||
        config->output_offset > 32 - server->nchnls ||
        (config->input_channels && config->input_offset > 32 - config->input_channels) ||
        (config->mode != ASIG_WASAPI_SHARED && config->mode != ASIG_WASAPI_EXCLUSIVE) ||
        (size_t)server->buffer_size > SIZE_MAX / 32 / sizeof(asig_sample) / 8)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    const char *ids[] = {config->input_device, config->output_device};
    for (size_t index = 0; index < 2; index++)
    {
        if (ids[index] && (!ids[index][0] ||
            !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, ids[index], -1, NULL, 0)))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    asig_wasapi_state *state = server->allocator.alloc(server->allocator.context, sizeof(*state));
    if (!state)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(state, 0, sizeof(*state));
    self->state = state;
    state->server = server;
    state->allocator = server->allocator;
    state->config = *config;
    state->frames = server->buffer_size;
    state->channels = server->nchnls;
    state->sample_rate = (unsigned int)server->sampling_rate;
    state->output_position = (size_t)state->frames;
    state->output = state->allocator.alloc(
        state->allocator.context,
        (size_t)state->frames * state->channels * sizeof(float)
    );
    if (config->output_device)
    {
        state->output_device = wide_path(config->output_device, &state->allocator);
    }

    if (config->input_device)
    {
        state->input_device = wide_path(config->input_device, &state->allocator);
    }

    if (config->input_channels)
    {
        size_t samples = (size_t)state->frames * config->input_channels;
        state->input = state->allocator.alloc(state->allocator.context, samples * sizeof(asig_sample));
        state->capture_capacity = samples * 8;
        state->capture_ring = state->allocator.alloc(
            state->allocator.context,
            state->capture_capacity * sizeof(asig_sample)
        );
    }

    if (!state->output || (config->output_device && !state->output_device) ||
        (config->input_device && !state->input_device) ||
        (config->input_channels && (!state->input || !state->capture_ring)))
    {
        free_storage(self);

        return ASIG_OUT_OF_MEMORY;
    }

    state->command_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    state->completion_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    state->playback.event = CreateEventW(NULL, FALSE, FALSE, NULL);
    state->capture.event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!state->command_event || !state->completion_event || !state->playback.event || !state->capture.event)
    {
        free_storage(self);

        return ASIG_IO_ERROR;
    }

    state->thread = CreateThread(NULL, 0, audio_worker, self, 0, &state->thread_id);
    if (!state->thread)
    {
        free_storage(self);

        return ASIG_IO_ERROR;
    }

    WaitForSingleObject(state->completion_event, INFINITE);
    asig_status result = state->result;
    if (result != ASIG_OK)
    {
        WaitForSingleObject(state->thread, INFINITE);
        free_storage(self);
    }

    return result;
}

static asig_status send_command(asig_wasapi_state *state, wasapi_command command)
{
    InterlockedExchange(&state->command, command);
    SetEvent(state->command_event);
    WaitForSingleObject(state->completion_event, INFINITE);

    return state->result;
}

asig_status asig_wasapi_activate(asig_wasapi *self)
{
    if (!self || !self->state || GetCurrentThreadId() == self->state->thread_id)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_wasapi_state *state = self->state;
    if (state->server->sampling_rate != state->sample_rate || state->server->buffer_size != state->frames ||
        state->server->nchnls != state->channels)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return send_command(state, WASAPI_ACTIVATE);
}

asig_status asig_wasapi_deactivate(asig_wasapi *self)
{
    if (!self || !self->state)
    {
        return ASIG_OK;
    }

    asig_wasapi_state *state = self->state;
    if (GetCurrentThreadId() == state->thread_id)
    {
        InterlockedExchange(&state->stop_requested, 1);

        return ASIG_OK;
    }

    return send_command(state, WASAPI_DEACTIVATE);
}

asig_status asig_wasapi_close(asig_wasapi *self)
{
    if (!self || !self->state)
    {
        return ASIG_OK;
    }

    asig_wasapi_state *state = self->state;
    if (GetCurrentThreadId() == state->thread_id)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    InterlockedExchange(&state->closing, 1);
    send_command(state, WASAPI_CLOSE);
    WaitForSingleObject(state->thread, INFINITE);
    free_storage(self);

    return ASIG_OK;
}

int asig_wasapi_is_usable(const asig_wasapi *self)
{
    return self && self->state && !atomic_read(&self->state->failed) && !atomic_read(&self->state->closing);
}

int asig_wasapi_is_callback_thread(const asig_wasapi *self)
{
    return self && self->state && GetCurrentThreadId() == self->state->thread_id;
}

asig_status asig_wasapi_get_info(const asig_wasapi *self, asig_wasapi_info *info)
{
    if (!self || !self->state || !info)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_wasapi_state *state = self->state;
    info->mode = state->config.mode;
    info->sample_rate = state->sample_rate;
    info->period_frames = state->playback.period_frames;
    info->buffer_frames = state->playback.buffer_frames;
    info->bits_per_sample = state->playback.format.Format.wBitsPerSample;
    info->valid_bits = state->playback.format.Samples.wValidBitsPerSample;
    info->floating_point = state->playback.format.SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT;
    info->low_latency_shared = state->playback.low_latency_shared;
    info->error = (int32_t)atomic_read(&state->error);

    return ASIG_OK;
}

asig_status asig_wasapi_enumerate(int input, asig_wasapi_device_fn visit, void *object)
{
    if (!visit)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    HRESULT initialized = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
    {
        return windows_status(initialized);
    }

    IMMDeviceEnumerator *enumerator = NULL;
    IMMDeviceCollection *devices = NULL;
    IMMDevice *default_device = NULL;
    wchar_t *default_id = NULL;
    UINT count = 0;
    HRESULT result = create_enumerator(&enumerator);
    if (SUCCEEDED(result))
    {
        result = IMMDeviceEnumerator_EnumAudioEndpoints(
            enumerator,
            input ? eCapture : eRender,
            DEVICE_STATE_ACTIVE,
            &devices
        );
    }

    if (SUCCEEDED(result))
    {
        result = IMMDeviceCollection_GetCount(devices, &count);
        if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(
            enumerator,
            input ? eCapture : eRender,
            eMultimedia,
            &default_device
        )))
        {
            IMMDevice_GetId(default_device, &default_id);
        }
    }

    for (UINT index = 0; SUCCEEDED(result) && index < count; index++)
    {
        IMMDevice *device = NULL;
        IPropertyStore *properties = NULL;
        wchar_t *id = NULL;
        PROPVARIANT name;
        PropVariantInit(&name);
        result = IMMDeviceCollection_Item(devices, index, &device);
        if (SUCCEEDED(result))
        {
            result = IMMDevice_GetId(device, &id);
        }

        if (SUCCEEDED(result) && SUCCEEDED(IMMDevice_OpenPropertyStore(device, STGM_READ, &properties)))
        {
            IPropertyStore_GetValue(properties, &PKEY_Device_FriendlyName, &name);
        }

        int keep_going = 1;
        if (SUCCEEDED(result))
        {
            char *utf8_id = utf8_text(id);
            char *utf8_name = utf8_text(name.vt == VT_LPWSTR ? name.pwszVal : id);
            if (!utf8_id || !utf8_name)
            {
                result = E_OUTOFMEMORY;
            }
            else
            {
                keep_going = visit(object, utf8_id, utf8_name, default_id && wcscmp(id, default_id) == 0);
            }

            free(utf8_id);
            free(utf8_name);
        }

        PropVariantClear(&name);
        CoTaskMemFree(id);
        if (properties)
        {
            IPropertyStore_Release(properties);
        }

        if (device)
        {
            IMMDevice_Release(device);
        }

        if (!keep_going)
        {
            break;
        }
    }

    CoTaskMemFree(default_id);
    if (default_device)
    {
        IMMDevice_Release(default_device);
    }

    if (devices)
    {
        IMMDeviceCollection_Release(devices);
    }

    if (enumerator)
    {
        IMMDeviceEnumerator_Release(enumerator);
    }

    if (SUCCEEDED(initialized))
    {
        CoUninitialize();
    }

    return windows_status(result);
}
