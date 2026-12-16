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

#include "asio_backend.h"

#include <windows.h>
#include <objbase.h>
#include <iasiodrv.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <climits>

/* Match both legacy long-based and fixed-width ASIO SDK integer parameters. */
typedef decltype(ASIOChannelInfo::channel) asig_asio_int;

/* Validated hardware sample representation, independent of SDK enum layout. */
struct asig_asio_format
{
    int bytes;
    int bits;
    int floating_point;
    int big_endian;
};

/* Owned driver resources; driver control is confined to the STA worker. */
struct asig_asio_state
{
    asig_server *server;
    asig_asio_config config;
    asig_asio_info info;
    IASIO *driver;
    CLSID clsid;
    HANDLE worker;
    HANDLE wake;
    HANDLE done;
    HWND window;
    DWORD worker_id;
    volatile LONG command;
    volatile LONG failed;
    volatile LONG stop_requested;
    volatile LONG active;
    volatile LONG error;
    asig_status result;
    int buffers_created;
    volatile LONG buffers_ready;
    int output_ready;
    int frames;
    int channels;
    int buffer_count;
    ASIOBufferInfo *buffers;
    asig_asio_format *formats;
    asig_sample *input;
    float *output;
};

/* ASIO's ownerless callback ABI permits one driver per instance of this backend. */
static PVOID volatile asio_owner;
/* Reserve independently from the owner pointer until worker teardown completes. */
static volatile LONG asio_reserved;
/* Count readers before acquiring the owner pointer so close can safely retire it. */
static volatile LONG asio_callbacks;
/* Detect callback control calls without making COM calls on the realtime thread. */
static thread_local asig_asio_state *asio_processing;

/* Commands submitted by a serialized host control thread. */
enum asig_asio_command
{
    ASIO_COMMAND_NONE,
    ASIO_COMMAND_START,
    ASIO_COMMAND_STOP,
    ASIO_COMMAND_PANEL,
    ASIO_COMMAND_CLOSE
};

static LONG asio_load(volatile LONG *value)
{
    return InterlockedCompareExchange(value, 0, 0);
}

static asig_asio_state *asio_enter(void)
{
    InterlockedIncrement(&asio_callbacks);
    asig_asio_state *self = static_cast<asig_asio_state *>(InterlockedCompareExchangePointer(&asio_owner, NULL, NULL));
    asio_processing = self;

    return self;
}

static void asio_leave(void)
{
    asio_processing = NULL;
    InterlockedDecrement(&asio_callbacks);
}

static void asio_fail(asig_asio_state *self, long error)
{
    InterlockedExchange(&self->error, error);
    InterlockedExchange(&self->failed, 1);
    InterlockedExchange(&self->stop_requested, 1);
    SetEvent(self->wake);
}

static int asio_format(ASIOSampleType type, asig_asio_format *format)
{
    std::memset(format, 0, sizeof(*format));
    int code = static_cast<int>(type);
    if (code >= 16 && code <= 27)
    {
        code -= 16;
    }
    else
    {
        format->big_endian = 1;
    }

    switch (code)
    {
        case 0:
            format->bytes = 2;
            format->bits = 16;
            break;
        case 1:
            format->bytes = 3;
            format->bits = 24;
            break;
        case 2:
            format->bytes = 4;
            format->bits = 32;
            break;
        case 3:
            format->bytes = 4;
            format->bits = 32;
            format->floating_point = 1;
            break;
        case 4:
            format->bytes = 8;
            format->bits = 64;
            format->floating_point = 1;
            break;
        case 8:
        case 9:
        case 10:
        case 11:
            format->bytes = 4;
            format->bits = code == 8 ? 16 : code == 9 ? 18 : code == 10 ? 20 : 24;
            break;
        default:
            return 0;
    }

    return 1;
}

static double asio_read(const unsigned char *source, const asig_asio_format *format)
{
    uint64_t word = 0;
    for (int index = 0; index < format->bytes; index++)
    {
        int shift = 8 * (format->big_endian ? format->bytes - 1 - index : index);
        word |= static_cast<uint64_t>(source[index]) << shift;
    }

    if (format->floating_point)
    {
        if (format->bytes == 4)
        {
            uint32_t bits = static_cast<uint32_t>(word);
            float sample;
            std::memcpy(&sample, &bits, sizeof(sample));

            return sample;
        }

        double sample;
        std::memcpy(&sample, &word, sizeof(sample));

        return sample;
    }

    /* ASIO aligned integers are right justified and sign extended in their 32-bit container. */
    uint64_t sign = UINT64_C(1) << (format->bits - 1);
    uint64_t mask = (sign << 1) - 1;
    int64_t sample = static_cast<int64_t>(word & mask);
    if (word & sign)
    {
        sample -= static_cast<int64_t>(sign << 1);
    }

    return static_cast<double>(sample) / static_cast<double>(sign);
}

static void asio_write(unsigned char *output, const asig_asio_format *format, double sample)
{
    uint64_t word;
    if (format->floating_point)
    {
        if (format->bytes == 4)
        {
            float value = static_cast<float>(sample);
            uint32_t bits;
            std::memcpy(&bits, &value, sizeof(bits));
            word = bits;
        }
        else
        {
            std::memcpy(&word, &sample, sizeof(word));
        }
    }
    else
    {
        double scale = std::ldexp(1.0, format->bits - 1);
        if (!std::isfinite(sample))
        {
            sample = 0;
        }

        sample = sample < -1 ? -1 : sample > 1 - 1 / scale ? 1 - 1 / scale : sample;
        word = static_cast<uint64_t>(static_cast<int64_t>(sample * scale));
    }

    for (int index = 0; index < format->bytes; index++)
    {
        int shift = 8 * (format->big_endian ? format->bytes - 1 - index : index);
        output[index] = static_cast<unsigned char>(word >> shift);
    }
}

static void asio_switch(asig_asio_int buffer_index, ASIOBool direct_process)
{
    (void)direct_process;
    asig_asio_state *self = asio_enter();
    if (!self)
    {
        asio_leave();

        return;
    }

    if (!asio_load(&self->buffers_ready))
    {
        asio_leave();

        return;
    }

    if (buffer_index < 0 || buffer_index > 1)
    {
        asio_fail(self, ASE_InvalidParameter);
        asio_leave();

        return;
    }

    int inputs = self->config.input_channels;
    for (int channel = inputs; channel < self->buffer_count; channel++)
    {
        std::memset(
            self->buffers[channel].buffers[buffer_index],
            0,
            static_cast<size_t>(self->frames) * self->formats[channel].bytes
        );
    }

    if (!asio_load(&self->failed) && !asio_load(&self->stop_requested) && asio_load(&self->active))
    {
        for (int channel = 0; channel < inputs; channel++)
        {
            const unsigned char *source = static_cast<const unsigned char *>(
                self->buffers[channel].buffers[buffer_index]
            );
            for (int frame = 0; frame < self->frames; frame++)
            {
                self->input[frame * inputs + channel] = static_cast<asig_sample>(
                    asio_read(source + frame * self->formats[channel].bytes, &self->formats[channel])
                );
            }
        }

        std::memset(self->output, 0, static_cast<size_t>(self->frames) * self->channels * sizeof(float));
        if (self->config.render)
        {
            self->config.render(self->config.context, self->input, self->output);
        }
        else
        {
            asig_server_process(self->server, self->output, NULL, NULL);
        }

        for (int channel = 0; channel < self->channels; channel++)
        {
            int index = inputs + channel;
            unsigned char *destination = static_cast<unsigned char *>(self->buffers[index].buffers[buffer_index]);
            for (int frame = 0; frame < self->frames; frame++)
            {
                asio_write(
                    destination + frame * self->formats[index].bytes,
                    &self->formats[index],
                    self->output[frame * self->channels + channel]
                );
            }
        }
    }

    if (self->output_ready)
    {
        self->driver->outputReady();
    }

    asio_leave();
}

static ASIOTime *asio_switch_time(ASIOTime *time, asig_asio_int buffer_index, ASIOBool direct_process)
{
    asio_switch(buffer_index, direct_process);

    return time;
}

static void asio_rate_changed(ASIOSampleRate sample_rate)
{
    asig_asio_state *self = asio_enter();
    if (self && sample_rate != self->info.sample_rate)
    {
        asio_fail(self, ASE_NoClock);
    }

    asio_leave();
}

static asig_asio_int asio_message(asig_asio_int selector, asig_asio_int value, void *message, double *option)
{
    (void)message;
    (void)option;
    if (selector == kAsioSelectorSupported)
    {
        return value == kAsioEngineVersion || value == kAsioResetRequest || value == kAsioResyncRequest ||
            value == kAsioLatenciesChanged || value == kAsioSupportsTimeInfo;
    }

    if (selector == kAsioEngineVersion)
    {
        return 2;
    }

    if (selector == kAsioSupportsTimeInfo)
    {
        return 1;
    }

    if (selector == kAsioResetRequest || selector == kAsioResyncRequest || selector == kAsioLatenciesChanged)
    {
        asig_asio_state *self = asio_enter();
        if (self)
        {
            asio_fail(self, ASE_InvalidMode);
        }

        asio_leave();

        return 1;
    }

    return 0;
}

asig_status asig_asio_enumerate(asig_asio_device_fn callback, void *context)
{
    if (!callback)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    HKEY root;
    LONG result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, KEY_READ, &root);
    if (result == ERROR_FILE_NOT_FOUND)
    {
        return ASIG_OK;
    }

    if (result != ERROR_SUCCESS)
    {
        return ASIG_IO_ERROR;
    }

    DWORD index = 0;
    wchar_t name[256];
    DWORD length;
    while (true)
    {
        length = 256;
        result = RegEnumKeyExW(root, index++, name, &length, NULL, NULL, NULL, NULL);
        if (result != ERROR_SUCCESS)
        {
            break;
        }

        HKEY key;
        if (RegOpenKeyExW(root, name, 0, KEY_READ, &key) != ERROR_SUCCESS)
        {
            continue;
        }

        wchar_t clsid[64] = {0};
        DWORD bytes = sizeof(clsid);
        DWORD type = 0;
        LONG found = RegQueryValueExW(key, L"CLSID", NULL, &type, reinterpret_cast<BYTE *>(clsid), &bytes);
        RegCloseKey(key);
        if (found != ERROR_SUCCESS || type != REG_SZ || bytes > sizeof(clsid) || clsid[63])
        {
            continue;
        }

        char id[192];
        char label[768];
        if (!WideCharToMultiByte(CP_UTF8, 0, clsid, -1, id, sizeof(id), NULL, NULL) ||
            !WideCharToMultiByte(CP_UTF8, 0, name, -1, label, sizeof(label), NULL, NULL))
        {
            continue;
        }

        if (!callback(context, id, label))
        {
            result = ERROR_NO_MORE_ITEMS;
            break;
        }
    }

    RegCloseKey(root);

    return result == ERROR_NO_MORE_ITEMS ? ASIG_OK : ASIG_IO_ERROR;
}

static int asio_first_driver(void *context, const char *id, const char *name)
{
    (void)name;
    std::strcpy(static_cast<char *>(context), id);

    return 0;
}

static int asio_valid_frames(long frames, const asig_asio_info *info)
{
    if (frames < info->minimum_frames || frames > info->maximum_frames)
    {
        return 0;
    }

    if (info->granularity == -1)
    {
        return frames > 0 && (frames & (frames - 1)) == 0;
    }

    if (info->granularity == 0)
    {
        return frames == info->preferred_frames;
    }

    return info->granularity > 0 && (frames - info->minimum_frames) % info->granularity == 0;
}

static asig_status asio_initialize(asig_asio_state *self)
{
    HRESULT result = CoCreateInstance(
        self->clsid,
        NULL,
        CLSCTX_INPROC_SERVER,
        self->clsid,
        reinterpret_cast<void **>(&self->driver)
    );
    if (FAILED(result))
    {
        self->error = result;

        return ASIG_IO_ERROR;
    }

    self->window = CreateWindowExW(0, L"STATIC", L"asig ASIO", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    if (!self->window || !self->driver->init(self->window))
    {
        self->error = ASE_NotPresent;

        return ASIG_IO_ERROR;
    }

    asig_asio_info *info = &self->info;
    asig_asio_int input_channels = 0;
    asig_asio_int output_channels = 0;
    asig_asio_int minimum_frames = 0;
    asig_asio_int maximum_frames = 0;
    asig_asio_int preferred_frames = 0;
    asig_asio_int granularity = 0;
    ASIOError error = self->driver->getChannels(&input_channels, &output_channels);
    if (error == ASE_OK)
    {
        error = self->driver->getBufferSize(
            &minimum_frames,
            &maximum_frames,
            &preferred_frames,
            &granularity
        );
    }

    if (error != ASE_OK)
    {
        self->error = error;

        return ASIG_IO_ERROR;
    }

    info->input_channels = input_channels;
    info->output_channels = output_channels;
    info->minimum_frames = minimum_frames;
    info->maximum_frames = maximum_frames;
    info->preferred_frames = preferred_frames;
    info->granularity = granularity;
    if (!asio_valid_frames(self->frames, info))
    {
        self->error = ASE_InvalidParameter;

        return ASIG_INVALID_ARGUMENT;
    }

    for (int index = 0; index < self->buffer_count; index++)
    {
        ASIOChannelInfo channel = {};
        channel.channel = self->buffers[index].channelNum;
        channel.isInput = self->buffers[index].isInput;
        long maximum = channel.isInput ? info->input_channels : info->output_channels;
        if (channel.channel < 0 || channel.channel >= maximum)
        {
            return ASIG_INVALID_ARGUMENT;
        }

        error = self->driver->getChannelInfo(&channel);
        if (error != ASE_OK)
        {
            self->error = error;

            return ASIG_IO_ERROR;
        }

        if (!asio_format(channel.type, &self->formats[index]))
        {
            return ASIG_UNSUPPORTED_FORMAT;
        }
    }

    error = self->driver->canSampleRate(info->sample_rate);
    if (error == ASE_OK)
    {
        error = self->driver->setSampleRate(info->sample_rate);
    }

    double actual = 0;
    if (error == ASE_OK)
    {
        error = self->driver->getSampleRate(&actual);
    }

    if (error != ASE_OK || actual != info->sample_rate)
    {
        self->error = error == ASE_OK ? static_cast<long>(ASE_NoClock) : error;

        return ASIG_UNSUPPORTED_FORMAT;
    }

    /* Storage must outlive createBuffers: some drivers retain the callbacks pointer. */
    static ASIOCallbacks callbacks = {asio_switch, asio_rate_changed, asio_message, asio_switch_time};
    InterlockedExchangePointer(&asio_owner, self);
    error = self->driver->createBuffers(self->buffers, self->buffer_count, self->frames, &callbacks);
    if (error != ASE_OK)
    {
        self->error = error;

        return ASIG_IO_ERROR;
    }

    self->buffers_created = 1;
    for (int index = 0; index < self->buffer_count; index++)
    {
        if (!self->buffers[index].buffers[0] || !self->buffers[index].buffers[1])
        {
            return ASIG_IO_ERROR;
        }

        if (!self->buffers[index].isInput)
        {
            for (int buffer = 0; buffer < 2; buffer++)
            {
                std::memset(
                    self->buffers[index].buffers[buffer],
                    0,
                    static_cast<size_t>(self->frames) * self->formats[index].bytes
                );
            }
        }
    }

    asig_asio_int input_latency = 0;
    asig_asio_int output_latency = 0;
    error = self->driver->getLatencies(&input_latency, &output_latency);
    if (error != ASE_OK)
    {
        self->error = error;

        return ASIG_IO_ERROR;
    }

    info->input_latency = input_latency;
    info->output_latency = output_latency;
    self->output_ready = self->driver->outputReady() == ASE_OK;
    InterlockedExchange(&self->buffers_ready, 1);

    return ASIG_OK;
}

static asig_status asio_stop(asig_asio_state *self)
{
    asig_status result = ASIG_OK;
    if (InterlockedExchange(&self->active, 0) && self->driver)
    {
        ASIOError error = self->driver->stop();
        if (error != ASE_OK)
        {
            asio_fail(self, error);
            result = ASIG_IO_ERROR;
        }
    }

    while (asio_load(&asio_callbacks))
    {
        Sleep(0);
    }

    return result;
}

static DWORD WINAPI asio_worker(void *object)
{
    asig_asio_state *self = static_cast<asig_asio_state *>(object);
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(com))
    {
        self->result = asio_initialize(self);
    }
    else
    {
        self->error = com;
        self->result = ASIG_IO_ERROR;
    }

    SetEvent(self->done);
    int closing = 0;
    while (!closing)
    {
        DWORD wait = MsgWaitForMultipleObjects(1, &self->wake, FALSE, INFINITE, QS_ALLINPUT);
        if (wait == WAIT_OBJECT_0 + 1)
        {
            MSG message;
            while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }

            continue;
        }

        LONG command = InterlockedExchange(&self->command, ASIO_COMMAND_NONE);
        if (command == ASIO_COMMAND_NONE)
        {
            if (asio_load(&self->stop_requested))
            {
                asio_stop(self);
            }

            continue;
        }

        self->result = ASIG_OK;
        if (asio_load(&self->stop_requested) || command == ASIO_COMMAND_STOP || command == ASIO_COMMAND_CLOSE)
        {
            self->result = asio_stop(self);
        }

        if (command == ASIO_COMMAND_START)
        {
            if (asio_load(&self->failed))
            {
                self->result = ASIG_IO_ERROR;
            }
            else if (!asio_load(&self->active))
            {
                InterlockedExchange(&self->stop_requested, 0);
                InterlockedExchange(&self->active, 1);
                ASIOError error = self->driver->start();
                if (error != ASE_OK)
                {
                    asio_fail(self, error);
                    asio_stop(self);
                    self->result = ASIG_IO_ERROR;
                }
            }
        }
        else if (command == ASIO_COMMAND_PANEL)
        {
            ASIOError error = self->driver->controlPanel();
            if (error != ASE_OK)
            {
                InterlockedExchange(&self->error, error);
                self->result = ASIG_IO_ERROR;
            }
        }
        else if (command == ASIO_COMMAND_CLOSE)
        {
            closing = 1;
        }

        if (command != ASIO_COMMAND_NONE && !closing)
        {
            SetEvent(self->done);
        }
    }

    InterlockedExchangePointer(&asio_owner, NULL);
    while (asio_load(&asio_callbacks))
    {
        Sleep(0);
    }

    if (self->buffers_created)
    {
        self->driver->disposeBuffers();
    }

    if (self->driver)
    {
        self->driver->Release();
    }

    if (self->window)
    {
        DestroyWindow(self->window);
    }

    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }

    return 0;
}

static asig_status asio_command(asig_asio_state *self, LONG command)
{
    ResetEvent(self->done);
    InterlockedExchange(&self->command, command);
    SetEvent(self->wake);
    WaitForSingleObject(self->done, INFINITE);

    return self->result;
}

asig_status asig_asio_open(asig_asio *self, asig_server *server, const asig_asio_config *config)
{
    if (!self || self->state || !server || !server->mix_buffer || server->stream_count || !config ||
        server->buffer_size <= 0 || server->nchnls <= 0 || config->input_channels < 0 ||
        config->input_offset < 0 || config->output_offset < 0 ||
        server->nchnls > INT_MAX - config->input_channels ||
        server->nchnls > INT_MAX - config->output_offset ||
        config->input_channels > INT_MAX - config->input_offset ||
        static_cast<size_t>(server->buffer_size) > SIZE_MAX / sizeof(asig_sample) / server->nchnls ||
        (config->input_channels &&
         static_cast<size_t>(server->buffer_size) > SIZE_MAX / sizeof(asig_sample) / config->input_channels))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (InterlockedCompareExchange(&asio_reserved, 1, 0))
    {
        self->error = ASE_InvalidMode;

        return ASIG_IO_ERROR;
    }

    asig_asio_state *state = static_cast<asig_asio_state *>(std::calloc(1, sizeof(*state)));
    if (!state)
    {
        InterlockedExchange(&asio_reserved, 0);

        return ASIG_OUT_OF_MEMORY;
    }

    self->state = state;
    self->error = 0;
    state->server = server;
    state->config = *config;
    state->frames = server->buffer_size;
    state->channels = server->nchnls;
    state->info.buffer_frames = state->frames;
    state->info.sample_rate = server->sampling_rate;
    state->buffer_count = config->input_channels + server->nchnls;
    state->buffers = static_cast<ASIOBufferInfo *>(std::calloc(state->buffer_count, sizeof(*state->buffers)));
    state->formats = static_cast<asig_asio_format *>(std::calloc(state->buffer_count, sizeof(*state->formats)));
    state->output = static_cast<float *>(std::calloc(
        static_cast<size_t>(state->frames) * state->channels,
        sizeof(float)
    ));
    if (config->input_channels)
    {
        state->input = static_cast<asig_sample *>(std::calloc(
            static_cast<size_t>(state->frames) * config->input_channels,
            sizeof(asig_sample)
        ));
    }

    state->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    state->done = CreateEventW(NULL, FALSE, FALSE, NULL);
    asig_status result = ASIG_OUT_OF_MEMORY;
    if (!state->buffers || !state->formats || !state->output || !state->wake || !state->done ||
        (config->input_channels && !state->input))
    {
        goto fail;
    }

    for (int index = 0; index < state->buffer_count; index++)
    {
        int input = index < config->input_channels;
        int channel = input ? index : index - config->input_channels;
        const int *selectors = input ? config->input_selectors : config->output_selectors;
        state->buffers[index].isInput = input ? ASIOTrue : ASIOFalse;
        state->buffers[index].channelNum = selectors ? selectors[channel] :
            channel + (input ? config->input_offset : config->output_offset);
        for (int previous = input ? 0 : config->input_channels; previous < index; previous++)
        {
            if (state->buffers[previous].channelNum == state->buffers[index].channelNum)
            {
                result = ASIG_INVALID_ARGUMENT;
                goto fail;
            }
        }
    }

    /* No caller-owned selector or string pointer is retained after open. */
    state->config.driver = NULL;
    state->config.input_selectors = NULL;
    state->config.output_selectors = NULL;
    {
        char first[192] = {0};
        const char *id = config->driver;
        if (!id)
        {
            result = asig_asio_enumerate(asio_first_driver, first);
            id = first;
        }

        wchar_t wide_id[64];
        if (!id || !*id || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, id, -1, wide_id, 64) ||
            FAILED(CLSIDFromString(wide_id, &state->clsid)))
        {
            state->error = ASE_NotPresent;
            result = ASIG_IO_ERROR;
            goto fail;
        }
    }

    state->worker = CreateThread(NULL, 0, asio_worker, state, 0, &state->worker_id);
    if (!state->worker)
    {
        result = ASIG_IO_ERROR;
        goto fail;
    }

    WaitForSingleObject(state->done, INFINITE);
    result = state->result;
    if (result != ASIG_OK)
    {
        goto fail;
    }

    return ASIG_OK;

fail:
    self->error = state->error;
    asig_asio_close(self);

    return result;
}

asig_status asig_asio_activate(asig_asio *self)
{
    if (!self || !self->state || asig_asio_is_callback_thread(self))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_asio_state *state = self->state;
    if (state->server->buffer_size != state->frames || state->server->nchnls != state->channels ||
        state->server->sampling_rate != state->info.sample_rate)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return asio_command(state, ASIO_COMMAND_START);
}

asig_status asig_asio_deactivate(asig_asio *self)
{
    if (!self || !self->state)
    {
        return ASIG_OK;
    }

    InterlockedExchange(&self->state->stop_requested, 1);
    if (asig_asio_is_callback_thread(self))
    {
        SetEvent(self->state->wake);

        return ASIG_OK;
    }

    return asio_command(self->state, ASIO_COMMAND_STOP);
}

asig_status asig_asio_close(asig_asio *self)
{
    if (!self || !self->state)
    {
        return ASIG_OK;
    }

    if (asig_asio_is_callback_thread(self))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_asio_state *state = self->state;
    if (state->worker)
    {
        InterlockedExchange(&state->command, ASIO_COMMAND_CLOSE);
        SetEvent(state->wake);
        WaitForSingleObject(state->worker, INFINITE);
        CloseHandle(state->worker);
    }

    if (state->wake)
    {
        CloseHandle(state->wake);
    }

    if (state->done)
    {
        CloseHandle(state->done);
    }

    std::free(state->buffers);
    std::free(state->formats);
    std::free(state->input);
    std::free(state->output);
    std::free(state);
    self->state = NULL;
    InterlockedExchange(&asio_reserved, 0);

    return ASIG_OK;
}

asig_status asig_asio_get_info(const asig_asio *self, asig_asio_info *info)
{
    if (!self || !self->state || !info)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    *info = self->state->info;
    info->error = asio_load(&self->state->error);

    return ASIG_OK;
}

asig_status asig_asio_control_panel(asig_asio *self)
{
    if (!self || !self->state || asig_asio_is_callback_thread(self) || asio_load(&self->state->active) ||
        !asig_asio_is_usable(self))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return asio_command(self->state, ASIO_COMMAND_PANEL);
}

int asig_asio_is_usable(const asig_asio *self)
{
    return self && self->state && !asio_load(&self->state->failed);
}

int asig_asio_is_callback_thread(const asig_asio *self)
{
    return self && self->state && asio_processing == self->state;
}
