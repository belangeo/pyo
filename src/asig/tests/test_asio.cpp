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

#include <windows.h>
#include <objbase.h>

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <cassert>
#include <cmath>
#include <cstring>

/* Replace driver discovery while exercising production COM worker/events and audio callbacks. */
static HRESULT WINAPI mock_create(REFCLSID class_id, LPUNKNOWN outer, DWORD flags, REFIID id, void **result);
/* Inject a deterministic driver without registering a COM DLL or touching real audio hardware. */
#define CoCreateInstance mock_create

#include "../src/asio_backend.cpp"

#undef CoCreateInstance

/* Simulated full-duplex driver with eight hardware channels and independent planar double buffers. */
struct mock_asio : IASIO
{
    DWORD thread_id;
    int references;
    int created;
    int started;
    int starts;
    int stops;
    int panels;
    int fail;
    int rate_mismatch;
    int type;
    long frames;
    double rate;
    ASIOCallbacks *callbacks;
    ASIOBufferInfo routing[16];
    unsigned char data[16][2][2048];

    void control_thread()
    {
        assert(GetCurrentThreadId() == thread_id);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **result) override
    {
        *result = this;
        AddRef();

        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ++references;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        control_thread();

        return --references;
    }

    ASIOBool init(void *window) override
    {
        thread_id = GetCurrentThreadId();
        assert(window);

        return fail == 1 ? ASIOFalse : ASIOTrue;
    }

    void getDriverName(char *name) override
    {
        std::strcpy(name, "asig fixture");
    }

    asig_asio_int getDriverVersion() override
    {
        return 1;
    }

    void getErrorMessage(char *message) override
    {
        std::strcpy(message, "fixture error");
    }

    ASIOError start() override
    {
        control_thread();
        starts++;
        if (fail == 4)
        {
            return ASE_HWMalfunction;
        }

        started = 1;

        return ASE_OK;
    }

    ASIOError stop() override
    {
        control_thread();
        started = 0;
        stops++;

        return ASE_OK;
    }

    ASIOError getChannels(asig_asio_int *input, asig_asio_int *output) override
    {
        control_thread();
        *input = *output = 8;

        return ASE_OK;
    }

    ASIOError getLatencies(asig_asio_int *input, asig_asio_int *output) override
    {
        control_thread();
        *input = 16;
        *output = 24;

        return ASE_OK;
    }

    ASIOError getBufferSize(
        asig_asio_int *minimum,
        asig_asio_int *maximum,
        asig_asio_int *preferred,
        asig_asio_int *granularity
    ) override
    {
        control_thread();
        *minimum = 8;
        *maximum = 256;
        *preferred = 64;
        *granularity = -1;

        return ASE_OK;
    }

    ASIOError canSampleRate(ASIOSampleRate sample_rate) override
    {
        control_thread();

        return sample_rate == 48000 || sample_rate == 96000 ? ASE_OK : ASE_NoClock;
    }

    ASIOError getSampleRate(ASIOSampleRate *sample_rate) override
    {
        control_thread();
        *sample_rate = rate_mismatch ? rate + 1 : rate;

        return ASE_OK;
    }

    ASIOError setSampleRate(ASIOSampleRate sample_rate) override
    {
        control_thread();
        rate = sample_rate;

        return ASE_OK;
    }

    ASIOError getClockSources(ASIOClockSource *, asig_asio_int *) override
    {
        return ASE_NotPresent;
    }

    ASIOError setClockSource(asig_asio_int) override
    {
        return ASE_NotPresent;
    }

    ASIOError getSamplePosition(ASIOSamples *, ASIOTimeStamp *) override
    {
        return ASE_NotPresent;
    }

    ASIOError getChannelInfo(ASIOChannelInfo *channel) override
    {
        control_thread();
        channel->type = static_cast<ASIOSampleType>(type);
        std::strcpy(channel->name, "fixture channel");

        return ASE_OK;
    }

    ASIOError createBuffers(
        ASIOBufferInfo *buffers,
        asig_asio_int count,
        asig_asio_int buffer_frames,
        ASIOCallbacks *hooks
    ) override
    {
        control_thread();
        if (fail == 3)
        {
            return ASE_NoMemory;
        }

        callbacks = hooks;
        frames = buffer_frames;
        created = 1;
        for (int index = 0; index < count; index++)
        {
            routing[index] = buffers[index];
            buffers[index].buffers[0] = data[index][0];
            buffers[index].buffers[1] = data[index][1];
        }

        return ASE_OK;
    }

    ASIOError disposeBuffers() override
    {
        control_thread();
        assert(!started);
        created = 0;

        return ASE_OK;
    }

    ASIOError controlPanel() override
    {
        control_thread();
        assert(!started);
        panels++;

        return ASE_OK;
    }

    ASIOError future(asig_asio_int, void *) override
    {
        return ASE_NotPresent;
    }

    ASIOError outputReady() override
    {
        return ASE_OK;
    }
};

/* Active fixture, initialized independently for each open. */
static mock_asio driver;
/* COM discovery failure injection. */
static int fail_factory;

static HRESULT WINAPI mock_create(REFCLSID class_id, LPUNKNOWN outer, DWORD flags, REFIID id, void **result)
{
    assert(IsEqualGUID(class_id, id) && !outer && flags == CLSCTX_INPROC_SERVER);
    if (fail_factory)
    {
        return REGDB_E_CLASSNOTREG;
    }

    driver.references++;
    *result = &driver;

    return S_OK;
}

/* Rendering state exercises callback stop/destruction guards on the host thread. */
struct render_state
{
    asig_asio *backend;
    int stop;
    int blocks;
    HANDLE entered;
    HANDLE proceed;
};

static void render(void *context, const asig_sample *input, float *output)
{
    render_state *state = static_cast<render_state *>(context);
    state->blocks++;
    for (int index = 0; index < 16; index++)
    {
        output[index] = static_cast<float>(input[index]);
    }

    assert(asig_asio_is_callback_thread(state->backend));
    assert(asig_asio_close(state->backend) == ASIG_INVALID_ARGUMENT);
    assert(asig_asio_activate(state->backend) == ASIG_INVALID_ARGUMENT);
    if (state->stop)
    {
        assert(asig_asio_deactivate(state->backend) == ASIG_OK);
    }

    if (state->entered)
    {
        SetEvent(state->entered);
        WaitForSingleObject(state->proceed, INFINITE);
    }
}

static DWORD WINAPI invoke_callback(void *object)
{
    (void)object;
    driver.callbacks->bufferSwitch(0, ASIOTrue);

    return 0;
}

static DWORD WINAPI close_driver(void *object)
{
    return asig_asio_close(static_cast<asig_asio *>(object)) == ASIG_OK ? 0 : 1;
}

static void codec_tests()
{
    const int types[] = {0, 1, 2, 3, 4, 8, 9, 10, 11, 16, 17, 18, 19, 20, 24, 25, 26, 27};
    for (unsigned int index = 0; index < sizeof(types) / sizeof(types[0]); index++)
    {
        asig_asio_format format;
        assert(asio_format(static_cast<ASIOSampleType>(types[index]), &format));
        unsigned char bytes[8] = {};
        asio_write(bytes, &format, -.5);
        assert(asio_read(bytes, &format) == -.5);
        if (!format.floating_point)
        {
            /* Independent expectation: right-justified signed -0.5 has the two top valid bits set. */
            uint64_t expected = UINT64_MAX << (format.bits - 2);
            for (int byte = 0; byte < format.bytes; byte++)
            {
                int shift = 8 * (format.big_endian ? format.bytes - byte - 1 : byte);
                assert(bytes[byte] == static_cast<unsigned char>(expected >> shift));
            }

            asio_write(bytes, &format, 2);
            assert(asio_read(bytes, &format) == 1 - std::ldexp(1.0, 1 - format.bits));
            asio_write(bytes, &format, -2);
            assert(asio_read(bytes, &format) == -1);
            asio_write(bytes, &format, NAN);
            assert(asio_read(bytes, &format) == 0);
        }
    }

    asig_asio_format format;
    assert(!asio_format(ASIOSTDSDInt8LSB1, &format));
    asig_asio_info info = {};
    info.minimum_frames = 8;
    info.maximum_frames = 128;
    info.preferred_frames = 64;
    info.granularity = -1;
    assert(asio_valid_frames(64, &info) && !asio_valid_frames(63, &info));
    info.granularity = 0;
    assert(asio_valid_frames(64, &info) && !asio_valid_frames(32, &info));
    info.granularity = 8;
    assert(asio_valid_frames(24, &info) && !asio_valid_frames(25, &info));
}

int main()
{
    codec_tests();
    asig_server server = {};
    asig_asio backend = {};
    asig_asio second = {};
    asig_asio_config config = {};
    config.driver = "{00000000-0000-0000-0000-000000000001}";
    config.input_channels = 2;
    int inputs[] = {7, 3};
    int outputs[] = {5, 2};
    config.input_selectors = inputs;
    config.output_selectors = outputs;
    render_state state = {&backend, 0, 0, NULL, NULL};
    config.render = render;
    config.context = &state;
    driver.type = ASIOSTInt24LSB;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 8, 2) == ASIG_OK);
    assert(asig_asio_activate(&backend) == ASIG_INVALID_ARGUMENT);
    assert(asig_asio_close(&backend) == ASIG_OK);
    assert(asig_asio_open(&backend, &server, &config) == ASIG_OK);
    assert(asig_asio_open(&second, &server, &config) == ASIG_IO_ERROR);
    assert(driver.routing[0].channelNum == 7 && driver.routing[1].channelNum == 3);
    assert(driver.routing[2].channelNum == 5 && driver.routing[3].channelNum == 2);
    assert(driver.thread_id != GetCurrentThreadId());
    asig_asio_info info;
    assert(asig_asio_get_info(&backend, &info) == ASIG_OK);
    assert(info.buffer_frames == 8 && info.sample_rate == 48000);
    assert(info.input_channels == 8 && info.output_channels == 8);
    assert(info.minimum_frames == 8 && info.maximum_frames == 256);
    assert(info.preferred_frames == 64 && info.granularity == -1);
    assert(info.input_latency == 16 && info.output_latency == 24);
    assert(asig_asio_control_panel(&backend) == ASIG_OK && driver.panels == 1);
    assert(asig_asio_activate(&backend) == ASIG_OK);
    assert(asig_asio_activate(&backend) == ASIG_OK && driver.starts == 1);
    assert(asig_asio_control_panel(&backend) == ASIG_INVALID_ARGUMENT);
    /* Independent 24-bit planar capture bytes: +0.25, -0.5. */
    for (int frame = 0; frame < 8; frame++)
    {
        driver.data[0][0][frame * 3 + 2] = 0x20;
        driver.data[1][0][frame * 3 + 2] = 0xc0;
    }

    driver.callbacks->bufferSwitch(0, ASIOTrue);
    assert(state.blocks == 1);
    for (int frame = 0; frame < 8; frame++)
    {
        assert(driver.data[2][0][frame * 3 + 2] == 0x20);
        assert(driver.data[3][0][frame * 3 + 2] == 0xc0);
    }

    state.stop = 1;
    driver.callbacks->bufferSwitch(0, ASIOTrue);
    assert(asig_asio_deactivate(&backend) == ASIG_OK && !driver.started);
    state.stop = 0;
    assert(asig_asio_activate(&backend) == ASIG_OK);
    assert(driver.callbacks->asioMessage(kAsioSelectorSupported, kAsioResetRequest, NULL, NULL) == 1);
    driver.callbacks->sampleRateDidChange(96000);
    assert(!asig_asio_is_usable(&backend));
    assert(asig_asio_activate(&backend) == ASIG_IO_ERROR);
    assert(asig_asio_close(&backend) == ASIG_OK);
    assert(!driver.references && !driver.created && !driver.started && !asio_load(&asio_reserved));
    /* Teardown must wait for borrowed renderer state in an in-flight callback. */
    assert(asig_asio_open(&backend, &server, &config) == ASIG_OK);
    assert(asig_asio_activate(&backend) == ASIG_OK);
    state.entered = CreateEventW(NULL, FALSE, FALSE, NULL);
    state.proceed = CreateEventW(NULL, FALSE, FALSE, NULL);
    assert(state.entered && state.proceed);
    HANDLE callback = CreateThread(NULL, 0, invoke_callback, NULL, 0, NULL);
    assert(callback && WaitForSingleObject(state.entered, 5000) == WAIT_OBJECT_0);
    HANDLE closing = CreateThread(NULL, 0, close_driver, &backend, 0, NULL);
    assert(closing && WaitForSingleObject(closing, 20) == WAIT_TIMEOUT);
    SetEvent(state.proceed);
    assert(WaitForSingleObject(callback, 5000) == WAIT_OBJECT_0);
    assert(WaitForSingleObject(closing, 5000) == WAIT_OBJECT_0);
    DWORD close_result;
    assert(GetExitCodeThread(closing, &close_result) && close_result == 0);
    CloseHandle(callback);
    CloseHandle(closing);
    CloseHandle(state.entered);
    CloseHandle(state.proceed);
    state.entered = state.proceed = NULL;
    assert(!backend.state && !driver.references && !driver.created);
    /* Failed initialization, partial buffers and clock mismatch release the global reservation. */
    for (int failure = 0; failure < 5; failure++)
    {
        fail_factory = failure == 0;
        driver.fail = failure == 1 ? 1 : failure == 2 ? 3 : 0;
        driver.rate_mismatch = failure == 3;
        driver.type = failure == 4 ? ASIOSTDSDInt8LSB1 : ASIOSTInt32LSB;
        assert(asig_asio_open(&backend, &server, &config) != ASIG_OK);
        assert(!backend.state && !driver.references && !driver.created && !asio_load(&asio_reserved));
    }

    fail_factory = driver.fail = driver.rate_mismatch = 0;
    driver.type = ASIOSTFloat64MSB;
    outputs[1] = 5;
    assert(asig_asio_open(&backend, &server, &config) == ASIG_INVALID_ARGUMENT);
    outputs[1] = 8;
    assert(asig_asio_open(&backend, &server, &config) == ASIG_INVALID_ARGUMENT);
    outputs[1] = 2;
    assert(asig_server_configure(&server, 48000, 9, 2) == ASIG_OK);
    assert(asig_asio_open(&backend, &server, &config) == ASIG_INVALID_ARGUMENT);
    assert(asig_server_configure(&server, 48000, 8, 2) == ASIG_OK);
    assert(asig_asio_open(&backend, &server, &config) == ASIG_OK);
    driver.fail = 4;
    assert(asig_asio_activate(&backend) == ASIG_IO_ERROR);
    assert(asig_asio_close(&backend) == ASIG_OK);
    assert(!driver.references && !driver.created);
    asig_server_destroy(&server);

    return 0;
}
