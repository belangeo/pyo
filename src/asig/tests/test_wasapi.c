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

/* SDK interfaces are declared before redirecting COM endpoint creation to the fixture. */
#define COBJMACROS

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <stddef.h>
#include <stdio.h>

/* Replace discovery only; production threading, events, negotiation, conversion, and cleanup remain real. */
static HRESULT WINAPI mock_create_instance(REFCLSID class_id, LPUNKNOWN outer, DWORD flags, REFIID id, void **result);
/* Route production COM discovery to deterministic endpoint objects. */
#define CoCreateInstance mock_create_instance

#include "../src/wasapi_backend.c"

#undef CoCreateInstance

/* Endpoint periods deliberately differ from the 127-frame DSP block. */
#define MOCK_FRAMES 192
/* Recover an endpoint fixture from one of its embedded COM interfaces. */
#define MOCK_ENDPOINT(pointer, member) ((mock_endpoint *)((BYTE *)(pointer) - offsetof(mock_endpoint, member)))

/* A deterministic COM endpoint with inspectable wire packets and actual Windows event handles. */
typedef struct
{
    IMMDevice device;
    IMMEndpoint direction;
    IAudioClient3 client;
    IAudioRenderClient render;
    IAudioCaptureClient capture;
    HANDLE event;
    WAVEFORMATEXTENSIBLE format;
    BYTE wire[16384];
    UINT32 acquired;
    int input;
    int started;
    volatile LONG packet_ready;
    volatile LONG writes;
    uint64_t rendered_frames;
} mock_endpoint;

/* Fault injection and aggregate ownership counters, reset only while no worker is running. */
typedef struct
{
    IMMDeviceEnumerator enumerator;
    IMMDeviceCollection collection;
    mock_endpoint playback;
    mock_endpoint capture;
    DWORD owner;
    volatile LONG references;
    volatile LONG blocks;
    volatile LONG notifications;
    volatile LONG fail_padding;
    volatile LONG capture_samples;
    volatile LONG capture_packets;
    UINT32 capture_frames;
    DWORD capture_flags;
    int enumeration_input;
    int client3_available;
    HRESULT client3_error;
    int native_bits;
    int reject_formats;
    int align_once;
    int fail_start;
    int initialize_count;
    int client3_count;
    int activations;
    int stop_in_callback;
    int auto_events;
    int output_offset;
    int output_channels;
    int sequence;
    int silent_graph;
    int silent_right;
    asig_wasapi *driver;
} mock_state;

/* Sole test fixture; every test closes all interfaces before resetting it. */
static mock_state mock;

static void check_thread(void)
{
    assert(mock.owner == GetCurrentThreadId());
}

static ULONG retain_reference(void)
{
    check_thread();

    return (ULONG)InterlockedIncrement(&mock.references);
}

static ULONG release_reference(void)
{
    check_thread();
    LONG count = InterlockedDecrement(&mock.references);
    assert(count >= 0);

    return (ULONG)count;
}

/* COM release signatures are type-specific while their lifetime contract is identical. */
#define MOCK_RELEASE(name, interface_type) \
    static ULONG STDMETHODCALLTYPE name(interface_type *object) \
    { \
        (void)object; \
        \
        return release_reference(); \
    }

MOCK_RELEASE(release_device, IMMDevice)
MOCK_RELEASE(release_direction, IMMEndpoint)
MOCK_RELEASE(release_client, IAudioClient3)
MOCK_RELEASE(release_render, IAudioRenderClient)
MOCK_RELEASE(release_capture, IAudioCaptureClient)
MOCK_RELEASE(release_enumerator, IMMDeviceEnumerator)
MOCK_RELEASE(release_collection, IMMDeviceCollection)

static HRESULT STDMETHODCALLTYPE query_client(IAudioClient3 *object, REFIID id, void **result)
{
    check_thread();
    *result = NULL;
    assert(IsEqualGUID(id, &client3_id));
    if (!mock.client3_available)
    {
        return E_NOINTERFACE;
    }

    *result = object;
    retain_reference();

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE initialize_client(
    IAudioClient3 *object,
    AUDCLNT_SHAREMODE mode,
    DWORD flags,
    REFERENCE_TIME duration,
    REFERENCE_TIME period,
    const WAVEFORMATEX *format,
    LPCGUID session
)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, client);
    (void)session;
    check_thread();
    mock.initialize_count++;
    if (mode == AUDCLNT_SHAREMODE_EXCLUSIVE)
    {
        assert(flags == AUDCLNT_STREAMFLAGS_EVENTCALLBACK);
        assert(period == duration && period > 0);
        if (mock.align_once)
        {
            mock.align_once = 0;

            return AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED;
        }
    }
    else
    {
        assert(flags & AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM);
        assert(period == 0);
    }

    assert(format->nSamplesPerSec == 48000);
    memset(&self->format, 0, sizeof(self->format));
    memcpy(&self->format, format, sizeof(WAVEFORMATEX) + format->cbSize);

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE buffer_size(IAudioClient3 *object, UINT32 *frames)
{
    (void)object;
    check_thread();
    *frames = MOCK_FRAMES;

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE current_padding(IAudioClient3 *object, UINT32 *frames)
{
    (void)object;
    check_thread();
    *frames = 0;

    return atomic_read(&mock.fail_padding) ? AUDCLNT_E_DEVICE_INVALIDATED : S_OK;
}

static HRESULT STDMETHODCALLTYPE supported_format(
    IAudioClient3 *object,
    AUDCLNT_SHAREMODE mode,
    const WAVEFORMATEX *format,
    WAVEFORMATEX **closest
)
{
    (void)object;
    check_thread();
    assert(mode == AUDCLNT_SHAREMODE_EXCLUSIVE && !closest);
    assert(format->nSamplesPerSec == 48000);
    int floating = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
        (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
            ((const WAVEFORMATEXTENSIBLE *)format)->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT);
    int supported = !mock.reject_formats && (mock.native_bits ?
        (!floating && format->wBitsPerSample == mock.native_bits) : floating);

    return supported ? S_OK : AUDCLNT_E_UNSUPPORTED_FORMAT;
}

static HRESULT STDMETHODCALLTYPE mix_format(IAudioClient3 *object, WAVEFORMATEX **format)
{
    (void)object;
    check_thread();
    *format = CoTaskMemAlloc(sizeof(WAVEFORMATEX));
    assert(*format);
    memset(*format, 0, sizeof(WAVEFORMATEX));
    (*format)->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    (*format)->nChannels = 2;
    (*format)->nSamplesPerSec = 48000;
    (*format)->wBitsPerSample = 32;

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE device_period(IAudioClient3 *object, REFERENCE_TIME *standard, REFERENCE_TIME *minimum)
{
    (void)object;
    check_thread();
    if (standard)
    {
        *standard = 20000;
    }

    if (minimum)
    {
        *minimum = 10000;
    }

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE start_client(IAudioClient3 *object)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, client);
    check_thread();
    if (mock.fail_start && !self->input)
    {
        return AUDCLNT_E_DEVICE_IN_USE;
    }

    self->started = 1;
    if (self->input)
    {
        InterlockedExchange(&self->packet_ready, 1);
    }

    if (mock.auto_events)
    {
        SetEvent(self->event);
    }

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE stop_client(IAudioClient3 *object)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, client);
    check_thread();
    self->started = 0;

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE reset_client(IAudioClient3 *object)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, client);
    check_thread();
    assert(!self->started && !self->acquired);
    InterlockedExchange(&self->packet_ready, 0);
    self->rendered_frames = 0;

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE set_event(IAudioClient3 *object, HANDLE event)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, client);
    check_thread();
    self->event = event;

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE get_service(IAudioClient3 *object, REFIID id, void **result)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, client);
    check_thread();
    assert(IsEqualGUID(id, self->input ? &capture_id : &render_id));
    *result = self->input ? (void *)&self->capture : (void *)&self->render;
    retain_reference();

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE engine_period(
    IAudioClient3 *object,
    const WAVEFORMATEX *format,
    UINT32 *standard,
    UINT32 *fundamental,
    UINT32 *minimum,
    UINT32 *maximum
)
{
    (void)object;
    check_thread();
    assert(format->nSamplesPerSec == 48000);
    *standard = 96;
    *fundamental = 16;
    *minimum = 48;
    *maximum = 192;

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE initialize_shared_client(
    IAudioClient3 *object,
    DWORD flags,
    UINT32 period,
    const WAVEFORMATEX *format,
    LPCGUID session
)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, client);
    (void)session;
    check_thread();
    assert(flags == AUDCLNT_STREAMFLAGS_EVENTCALLBACK);
    assert(period >= 48 && period <= 192 && period % 16 == 0);
    mock.client3_count++;
    if (FAILED(mock.client3_error))
    {
        return mock.client3_error;
    }

    memcpy(&self->format, format, sizeof(WAVEFORMATEX) + format->cbSize);

    return S_OK;
}

/* Interface prefix matches IAudioClient, IAudioClient2, and IAudioClient3 as required by COM. */
static IAudioClient3Vtbl client_vtable = {
    .QueryInterface = query_client,
    .Release = release_client,
    .Initialize = initialize_client,
    .GetBufferSize = buffer_size,
    .GetCurrentPadding = current_padding,
    .IsFormatSupported = supported_format,
    .GetMixFormat = mix_format,
    .GetDevicePeriod = device_period,
    .Start = start_client,
    .Stop = stop_client,
    .Reset = reset_client,
    .SetEventHandle = set_event,
    .GetService = get_service,
    .GetSharedModeEnginePeriod = engine_period,
    .InitializeSharedAudioStream = initialize_shared_client
};

static HRESULT STDMETHODCALLTYPE render_buffer(IAudioRenderClient *object, UINT32 frames, BYTE **data)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, render);
    check_thread();
    assert(!self->acquired && frames == MOCK_FRAMES);
    assert((size_t)frames * self->format.Format.nBlockAlign <= sizeof(self->wire));
    self->acquired = frames;
    memset(self->wire, 0xcc, sizeof(self->wire));
    *data = self->wire;

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE release_render_buffer(IAudioRenderClient *object, UINT32 frames, DWORD flags)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, render);
    check_thread();
    assert(self->acquired == frames);
    self->acquired = 0;
    if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT))
    {
        for (UINT32 frame = 0; frame < frames; frame++)
        {
            for (int channel = 0; channel < self->format.Format.nChannels; channel++)
            {
                size_t offset = (size_t)frame * self->format.Format.nBlockAlign +
                    (size_t)channel * self->format.Format.wBitsPerSample / 8;
                int output_channel = channel - mock.output_offset;
                float expected = output_channel < 0 ? 0 : (output_channel % 2 ? -0.25f : 0.25f);
                if (channel >= mock.output_offset && mock.sequence)
                {
                    expected += (float)((self->rendered_frames + frame) % 8) / 64;
                }

                if (mock.silent_graph || (mock.silent_right && output_channel >= 0 && output_channel % 2))
                {
                    expected = 0;
                }

                if (self->format.Format.wBitsPerSample == 16)
                {
                    int16_t value;
                    memcpy(&value, self->wire + offset, 2);
                    assert(value == (int16_t)(expected * 32768));
                }
                else
                {
                    float value;
                    memcpy(&value, self->wire + offset, 4);
                    assert(value == expected);
                }
            }
        }
    }

    self->rendered_frames += frames;
    InterlockedIncrement(&self->writes);
    if (mock.capture.started)
    {
        InterlockedExchange(&mock.capture.packet_ready, 1);
        if (mock.auto_events)
        {
            SetEvent(mock.capture.event);
        }
    }

    if (self->started && mock.auto_events)
    {
        SetEvent(self->event);
    }

    return S_OK;
}

/* Render packets expose the exact bytes sent to a physical endpoint. */
static IAudioRenderClientVtbl render_vtable = {
    .Release = release_render,
    .GetBuffer = render_buffer,
    .ReleaseBuffer = release_render_buffer
};

static HRESULT STDMETHODCALLTYPE capture_buffer(
    IAudioCaptureClient *object,
    BYTE **data,
    UINT32 *frames,
    DWORD *flags,
    UINT64 *position,
    UINT64 *timestamp
)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, capture);
    (void)position;
    (void)timestamp;
    check_thread();
    assert(atomic_read(&self->packet_ready) && !self->acquired);
    self->acquired = mock.capture_frames;
    assert((size_t)mock.capture_frames * self->format.Format.nBlockAlign <= sizeof(self->wire));
    for (UINT32 frame = 0; frame < mock.capture_frames; frame++)
    {
        for (int channel = 0; channel < self->format.Format.nChannels; channel++)
        {
            size_t offset = (size_t)frame * self->format.Format.nBlockAlign +
                (size_t)channel * self->format.Format.wBitsPerSample / 8;
            if (self->format.Format.wBitsPerSample == 16)
            {
                int16_t value = channel ? 8192 : 28672;
                memcpy(self->wire + offset, &value, 2);
            }
            else
            {
                float value = channel ? 0.25f : 0.875f;
                memcpy(self->wire + offset, &value, 4);
            }
        }
    }

    *data = mock.capture_flags & AUDCLNT_BUFFERFLAGS_SILENT ? NULL : self->wire;
    *frames = mock.capture_frames;
    *flags = mock.capture_flags;
    InterlockedIncrement(&mock.capture_packets);

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE release_capture_buffer(IAudioCaptureClient *object, UINT32 frames)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, capture);
    check_thread();
    assert(self->acquired == frames);
    self->acquired = 0;
    InterlockedExchange(&self->packet_ready, 0);

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE next_packet(IAudioCaptureClient *object, UINT32 *frames)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, capture);
    check_thread();
    *frames = atomic_read(&self->packet_ready) ? mock.capture_frames : 0;

    return S_OK;
}

/* Capture packets independently encode an offset channel distinct from the selected channel. */
static IAudioCaptureClientVtbl capture_vtable = {
    .Release = release_capture,
    .GetBuffer = capture_buffer,
    .ReleaseBuffer = release_capture_buffer,
    .GetNextPacketSize = next_packet
};

static HRESULT STDMETHODCALLTYPE query_device(IMMDevice *object, REFIID id, void **result)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, device);
    check_thread();
    assert(IsEqualGUID(id, &endpoint_id));
    *result = &self->direction;
    retain_reference();

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE activate_device(
    IMMDevice *object,
    REFIID id,
    DWORD flags,
    PROPVARIANT *parameters,
    void **result
)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, device);
    (void)flags;
    (void)parameters;
    check_thread();
    assert(IsEqualGUID(id, &client_id));
    *result = &self->client;
    mock.activations++;
    retain_reference();

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE device_id(IMMDevice *object, LPWSTR *id)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, device);
    check_thread();
    const wchar_t *name = self->input ? L"mock-capture" : L"mock-render";
    size_t bytes = (wcslen(name) + 1) * sizeof(wchar_t);
    *id = CoTaskMemAlloc(bytes);
    assert(*id);
    memcpy(*id, name, bytes);

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE no_properties(IMMDevice *object, DWORD mode, IPropertyStore **properties)
{
    (void)object;
    (void)mode;
    *properties = NULL;

    return E_NOTIMPL;
}

/* Endpoint discovery retains no COM resources after the driver closes. */
static IMMDeviceVtbl device_vtable = {
    .QueryInterface = query_device,
    .Release = release_device,
    .Activate = activate_device,
    .OpenPropertyStore = no_properties,
    .GetId = device_id
};

static HRESULT STDMETHODCALLTYPE device_flow(IMMEndpoint *object, EDataFlow *flow)
{
    mock_endpoint *self = MOCK_ENDPOINT(object, direction);
    check_thread();
    *flow = self->input ? eCapture : eRender;

    return S_OK;
}

/* Explicit endpoint IDs are checked for playback/capture direction. */
static IMMEndpointVtbl direction_vtable = {
    .Release = release_direction,
    .GetDataFlow = device_flow
};

static HRESULT STDMETHODCALLTYPE default_device(
    IMMDeviceEnumerator *object,
    EDataFlow flow,
    ERole role,
    IMMDevice **result
)
{
    (void)object;
    (void)role;
    check_thread();
    *result = flow == eCapture ? &mock.capture.device : &mock.playback.device;
    retain_reference();

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE named_device(IMMDeviceEnumerator *object, LPCWSTR name, IMMDevice **result)
{
    if (wcscmp(name, L"missing") == 0)
    {
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }

    return default_device(object, wcscmp(name, L"mock-capture") == 0 ? eCapture : eRender, eMultimedia, result);
}

static HRESULT STDMETHODCALLTYPE collection_count(IMMDeviceCollection *object, UINT *count)
{
    (void)object;
    check_thread();
    *count = 1;

    return S_OK;
}

static HRESULT STDMETHODCALLTYPE collection_item(IMMDeviceCollection *object, UINT index, IMMDevice **result)
{
    (void)object;
    assert(index == 0);

    return default_device(&mock.enumerator, mock.enumeration_input ? eCapture : eRender, eMultimedia, result);
}

/* One active device is sufficient to validate borrowed strings and early enumeration termination. */
static IMMDeviceCollectionVtbl collection_vtable = {
    .Release = release_collection,
    .GetCount = collection_count,
    .Item = collection_item
};

static HRESULT STDMETHODCALLTYPE enum_devices(
    IMMDeviceEnumerator *object,
    EDataFlow flow,
    DWORD mask,
    IMMDeviceCollection **result
)
{
    (void)object;
    assert(mask == DEVICE_STATE_ACTIVE);
    mock.enumeration_input = flow == eCapture;
    *result = &mock.collection;
    retain_reference();

    return S_OK;
}

/* Only the interfaces used by the production backend are provided by the simulated enumerator. */
static IMMDeviceEnumeratorVtbl enumerator_vtable = {
    .Release = release_enumerator,
    .EnumAudioEndpoints = enum_devices,
    .GetDefaultAudioEndpoint = default_device,
    .GetDevice = named_device
};

static HRESULT WINAPI mock_create_instance(REFCLSID class_id, LPUNKNOWN outer, DWORD flags, REFIID id, void **result)
{
    (void)outer;
    (void)flags;
    assert(IsEqualGUID(class_id, &enumerator_class));
    assert(IsEqualGUID(id, &enumerator_id));
    mock.owner = GetCurrentThreadId();
    *result = &mock.enumerator;
    retain_reference();

    return S_OK;
}

static void reset_mock(void)
{
    assert(!mock.references);
    memset(&mock, 0, sizeof(mock));
    mock.client3_available = 1;
    mock.output_channels = 2;
    mock.capture_frames = MOCK_FRAMES;
    mock.enumerator.lpVtbl = &enumerator_vtable;
    mock.collection.lpVtbl = &collection_vtable;
    mock_endpoint *endpoints[] = {&mock.playback, &mock.capture};
    for (int index = 0; index < 2; index++)
    {
        mock_endpoint *self = endpoints[index];
        self->device.lpVtbl = &device_vtable;
        self->direction.lpVtbl = &direction_vtable;
        self->client.lpVtbl = &client_vtable;
        self->render.lpVtbl = &render_vtable;
        self->capture.lpVtbl = &capture_vtable;
        self->input = index;
    }
}

static void render_hook(void *context, const asig_sample *input, float *output)
{
    asig_wasapi *self = context;
    check_thread();
    assert(asig_wasapi_is_callback_thread(self));
    assert(asig_wasapi_activate(self) == ASIG_INVALID_ARGUMENT);
    assert(asig_wasapi_close(self) == ASIG_INVALID_ARGUMENT);
    for (int index = 0; index < 127; index++)
    {
        if (input && input[index] != 0)
        {
            assert(input[index] == (asig_sample)0.25);
            InterlockedIncrement(&mock.capture_samples);
        }
    }

    for (int index = 0; index < 127 * mock.output_channels; index++)
    {
        int channel = index % mock.output_channels;
        output[index] = channel % 2 ? -0.25f : 0.25f;
        if (mock.sequence)
        {
            output[index] += (float)((mock.blocks * 127 + index / mock.output_channels) % 8) / 64;
        }

        if (mock.silent_right && channel % 2)
        {
            output[index] = 0;
        }
    }

    InterlockedIncrement(&mock.blocks);
    if (mock.stop_in_callback && atomic_read(&mock.blocks) >= 8)
    {
        assert(asig_wasapi_deactivate(self) == ASIG_OK);
    }
}

static void failed_hook(void *context)
{
    asig_wasapi *self = context;
    assert(asig_wasapi_close(self) == ASIG_INVALID_ARGUMENT);
    InterlockedIncrement(&mock.notifications);
}

static void prepare(asig_server *server, asig_wasapi_config *config, asig_wasapi *driver)
{
    reset_mock();
    assert(asig_server_init(server, NULL) == ASIG_OK);
    assert(asig_server_configure(server, 48000, 127, 2) == ASIG_OK);
    memset(config, 0, sizeof(*config));
    config->hooks.context = driver;
    config->hooks.render = render_hook;
    config->hooks.unavailable = failed_hook;
    mock.driver = driver;
}

static void wait_count(volatile LONG *value, LONG count)
{
    for (int wait = 0; wait < 2000 && atomic_read(value) < count; wait++)
    {
        Sleep(1);
    }

    assert(atomic_read(value) >= count);
}

static void test_shared_blocks(void)
{
    asig_server server = {0};
    asig_wasapi driver = {0};
    asig_wasapi_config config;
    prepare(&server, &config, &driver);
    config.period_frames = 70;
    mock.sequence = 1;
    config.output_offset = mock.output_offset = 1;
    assert(asig_wasapi_open(&driver, &server, &config) == ASIG_OK);
    asig_wasapi_info info;
    assert(asig_wasapi_get_info(&driver, &info) == ASIG_OK);
    assert(info.low_latency_shared && info.period_frames == 80 && info.buffer_frames == MOCK_FRAMES);
    assert(asig_wasapi_activate(&driver) == ASIG_OK);
    assert(mock.blocks == 2 && mock.playback.writes == 1);
    SetEvent(mock.playback.event);
    wait_count(&mock.playback.writes, 2);
    assert(asig_wasapi_deactivate(&driver) == ASIG_OK);
    assert(mock.blocks == 4);
    mock.sequence = 0;
    assert(asig_wasapi_activate(&driver) == ASIG_OK);
    assert(mock.blocks == 6);
    assert(asig_wasapi_deactivate(&driver) == ASIG_OK);
    assert(asig_wasapi_close(&driver) == ASIG_OK && !mock.references);
    assert(server.buffer_size == 127 && server.sampling_rate == 48000 && server.nchnls == 2);
    asig_server_destroy(&server);
}

static void test_shared_left_only(void)
{
    asig_server server = {0};
    asig_wasapi driver = {0};
    asig_wasapi_config config;
    prepare(&server, &config, &driver);
    mock.sequence = 1;
    mock.silent_right = 1;
    mock.auto_events = 1;
    mock.stop_in_callback = 1;
    assert(asig_wasapi_open(&driver, &server, &config) == ASIG_OK);
    assert(asig_wasapi_activate(&driver) == ASIG_OK);
    wait_count(&mock.blocks, 8);
    assert(asig_wasapi_deactivate(&driver) == ASIG_OK);
    assert(asig_wasapi_close(&driver) == ASIG_OK && !mock.references);
    asig_server_destroy(&server);
}

static void test_default_renderer_and_dimensions(void)
{
    asig_server server = {0};
    asig_wasapi driver = {0};
    asig_wasapi_config config;
    prepare(&server, &config, &driver);
    config.hooks.render = NULL;
    mock.silent_graph = 1;
    assert(asig_wasapi_open(&driver, &server, &config) == ASIG_OK);
    assert(asig_wasapi_open(&driver, &server, &config) == ASIG_INVALID_ARGUMENT);
    server.buffer_size++;
    assert(asig_wasapi_activate(&driver) == ASIG_INVALID_ARGUMENT);
    server.buffer_size--;
    assert(asig_wasapi_activate(&driver) == ASIG_OK);
    assert(server.elapsed_samples == 254);
    assert(asig_wasapi_deactivate(&driver) == ASIG_OK);
    assert(asig_wasapi_close(&driver) == ASIG_OK && !mock.references);
    asig_server_destroy(&server);
}

static void test_shared_fallback(void)
{
    for (int scenario = 0; scenario < 3; scenario++)
    {
        asig_server server = {0};
        asig_wasapi driver = {0};
        asig_wasapi_config config;
        prepare(&server, &config, &driver);
        mock.client3_available = scenario != 0;
        mock.client3_error = scenario == 1 ? AUDCLNT_E_ENGINE_PERIODICITY_LOCKED : S_OK;
        config.period_frames = scenario == 2 ? 1000 : 0;
        assert(asig_wasapi_open(&driver, &server, &config) == ASIG_OK);
        asig_wasapi_info info;
        assert(asig_wasapi_get_info(&driver, &info) == ASIG_OK);
        assert(!info.low_latency_shared && mock.initialize_count == 1 && mock.activations == 2);
        assert(asig_wasapi_close(&driver) == ASIG_OK && !mock.references);
        asig_server_destroy(&server);
    }
}

static void test_exclusive_and_capture(void)
{
    for (int pcm = 0; pcm < 2; pcm++)
    {
        asig_server server = {0};
        asig_wasapi driver = {0};
        asig_wasapi_config config;
        prepare(&server, &config, &driver);
        mock.native_bits = pcm ? 16 : 0;
        mock.align_once = 1;
        mock.auto_events = 1;
        mock.stop_in_callback = 1;
        config.mode = ASIG_WASAPI_EXCLUSIVE;
        config.input_channels = 1;
        config.input_offset = 1;
        config.input_device = "mock-capture";
        config.output_device = "mock-render";
        assert(asig_wasapi_open(&driver, &server, &config) == ASIG_OK);
        asig_wasapi_info info;
        assert(asig_wasapi_get_info(&driver, &info) == ASIG_OK);
        assert(info.mode == ASIG_WASAPI_EXCLUSIVE && !info.low_latency_shared);
        assert(info.sample_rate == 48000 && info.period_frames == MOCK_FRAMES);
        assert(info.bits_per_sample == (pcm ? 16 : 32) && info.floating_point == !pcm);
        assert(asig_wasapi_activate(&driver) == ASIG_OK);
        wait_count(&mock.blocks, 8);
        assert(asig_wasapi_deactivate(&driver) == ASIG_OK);
        assert(mock.capture_samples > 0 && mock.blocks == 8);
        assert(!mock.playback.started && !mock.capture.started);
        assert(asig_wasapi_close(&driver) == ASIG_OK && !mock.references);
        asig_server_destroy(&server);
    }
}

static void test_failures(void)
{
    for (int scenario = 0; scenario < 5; scenario++)
    {
        asig_server server = {0};
        asig_wasapi driver = {0};
        asig_wasapi_config config;
        prepare(&server, &config, &driver);
        if (scenario == 0)
        {
            config.mode = ASIG_WASAPI_EXCLUSIVE;
            mock.reject_formats = 1;
            assert(asig_wasapi_open(&driver, &server, &config) == ASIG_UNSUPPORTED_FORMAT);
        }
        else if (scenario <= 2)
        {
            config.output_device = scenario == 1 ? "missing" : "mock-capture";
            assert(asig_wasapi_open(&driver, &server, &config) == ASIG_IO_ERROR);
        }
        else
        {
            assert(asig_wasapi_open(&driver, &server, &config) == ASIG_OK);
            if (scenario == 3)
            {
                mock.fail_start = 1;
                assert(asig_wasapi_activate(&driver) == ASIG_IO_ERROR);
            }
            else
            {
                assert(asig_wasapi_activate(&driver) == ASIG_OK);
                InterlockedExchange(&mock.fail_padding, 1);
                SetEvent(mock.playback.event);
            }

            wait_count(&mock.notifications, 1);
            assert(!asig_wasapi_is_usable(&driver));
            assert(mock.notifications == 1);
            assert(asig_wasapi_close(&driver) == ASIG_OK);
        }

        assert(!driver.state && !mock.references);
        asig_server_destroy(&server);
    }
}

static void test_capture_discontinuity_and_silence(void)
{
    for (int silent = 0; silent < 2; silent++)
    {
        asig_server server = {0};
        asig_wasapi driver = {0};
        asig_wasapi_config config;
        prepare(&server, &config, &driver);
        mock.capture_frames = 2048;
        mock.capture_flags = AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY |
            (silent ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
        mock.auto_events = mock.stop_in_callback = 1;
        config.input_channels = 1;
        config.input_offset = 1;
        assert(asig_wasapi_open(&driver, &server, &config) == ASIG_OK);
        assert(asig_wasapi_activate(&driver) == ASIG_OK);
        wait_count(&mock.blocks, 8);
        assert(asig_wasapi_deactivate(&driver) == ASIG_OK);
        assert(mock.capture_packets > 0);
        assert(silent ? mock.capture_samples == 0 : mock.capture_samples > 0);
        assert(asig_wasapi_close(&driver) == ASIG_OK && !mock.references);
        asig_server_destroy(&server);
    }
}

/* Exhaustive individual allocation failures must leave no state or outstanding allocation behind. */
typedef struct
{
    int remaining;
    int live;
} allocation_state;

static void *allocate(void *context, size_t size)
{
    allocation_state *state = context;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *result = malloc(size);
    state->live += result != NULL;

    return result;
}

static void *resize(void *context, void *pointer, size_t size)
{
    if (!pointer)
    {
        return allocate(context, size);
    }

    return realloc(pointer, size);
}

static void release(void *context, void *pointer)
{
    allocation_state *state = context;
    state->live -= pointer != NULL;
    free(pointer);
}

static void test_allocation_failures(void)
{
    for (int failure = 0; failure < 6; failure++)
    {
        reset_mock();
        allocation_state state = {-1, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_server server = {0};
        asig_wasapi driver = {0};
        asig_wasapi_config config = {0};
        assert(asig_server_init(&server, &allocator) == ASIG_OK);
        assert(asig_server_configure(&server, 48000, 127, 2) == ASIG_OK);
        config.input_channels = 1;
        config.input_device = "mock-capture";
        config.output_device = "mock-render";
        state.remaining = failure;
        assert(asig_wasapi_open(&driver, &server, &config) == ASIG_OUT_OF_MEMORY);
        assert(!driver.state && !mock.references);
        assert(asig_wasapi_close(&driver) == ASIG_OK);
        asig_server_destroy(&server);
        assert(!state.live);
    }
}

static int inspect_device(void *object, const char *id, const char *name, int is_default)
{
    int *count = object;
    assert(strcmp(id, "mock-render") == 0 && strcmp(name, id) == 0 && is_default);
    (*count)++;

    return 0;
}

static void test_enumeration_and_pcm(void)
{
    reset_mock();
    int count = 0;
    assert(asig_wasapi_enumerate(0, inspect_device, &count) == ASIG_OK);
    assert(count == 1 && !mock.references);
    const int formats[][2] = {{16, 16}, {24, 24}, {32, 24}, {32, 32}};
    for (size_t index = 0; index < sizeof(formats) / sizeof(formats[0]); index++)
    {
        WAVEFORMATEXTENSIBLE format = {0};
        format.Format.wBitsPerSample = (WORD)formats[index][0];
        format.Samples.wValidBitsPerSample = (WORD)formats[index][1];
        BYTE data[4] = {0};
        encode_sample(data, &format, 0.5f);
        assert(data[formats[index][0] / 8 - 1] == 0x40);
        assert(decode_sample(data, &format) == (asig_sample)0.5);
        encode_sample(data, &format, -1);
        assert(data[formats[index][0] / 8 - 1] == 0x80);
        assert(decode_sample(data, &format) == -1);
        encode_sample(data, &format, INFINITY);
        assert(decode_sample(data, &format) == 0);
    }
}

int main(void)
{
    test_shared_blocks();
    test_shared_left_only();
    test_default_renderer_and_dimensions();
    test_shared_fallback();
    test_exclusive_and_capture();
    test_failures();
    test_capture_discontinuity_and_silence();
    test_allocation_failures();
    test_enumeration_and_pcm();
    puts("WASAPI COM ownership, periods, shared fallback, exclusive PCM, capture and failures passed");

    return 0;
}
