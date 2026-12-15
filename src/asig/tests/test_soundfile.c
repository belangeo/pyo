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

/* Request large-file seeks for the sparse-offset parser regression. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#endif // _WIN32

#include "asig.h"
#include "wav_file.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Allocation counter and exhaustive failure injection. */
typedef struct
{
    int remaining, live, calls;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *data = malloc(bytes);
    if (data)
    {
        state->live++;
    }

    return data;
}

static void *resize(void *context, void *data, size_t bytes)
{
    if (!data)
    {
        return allocate(context, bytes);
    }

    allocation_state *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    return realloc(data, bytes);
}

static void release(void *context, void *data)
{
    allocation_state *state = context;
    if (data)
    {
        state->live--;
        free(data);
    }
}

static void oversized_transfers(asig_soundfile *self, int write)
{
    size_t float_frames = SIZE_MAX / (size_t)self->info.channels / sizeof(float) + 1;
    size_t double_frames = SIZE_MAX / (size_t)self->info.channels / sizeof(double) + 1;
    float float_sample = 0;
    double double_sample = 0;
    size_t actual = 99;
    asig_status status = write ? asig_soundfile_write_float(self, &float_sample, float_frames, &actual) :
                                 asig_soundfile_read_float(self, &float_sample, float_frames, &actual);
    assert(status == ASIG_INVALID_ARGUMENT && actual == 0);
    actual = 99;
    status = write ? asig_soundfile_write_double(self, &double_sample, double_frames, &actual) :
                     asig_soundfile_read_double(self, &double_sample, double_frames, &actual);
    assert(status == ASIG_INVALID_ARGUMENT && actual == 0);
}

static void formats_and_frames(void)
{
    const uint32_t encodings[] = {ASIG_FORMAT_PCM_U8, ASIG_FORMAT_PCM_16, ASIG_FORMAT_PCM_24,
                                 ASIG_FORMAT_PCM_32, ASIG_FORMAT_FLOAT, ASIG_FORMAT_DOUBLE};
    for (size_t encoding = 0; encoding < sizeof(encodings) / sizeof(*encodings); encoding++)
    {
        for (int channels = 1; channels <= 3; channels++)
        {
            const char *path = "asig-test-frames.wav";
            asig_soundfile file = {0};
            asig_soundfile_info info = {0};
            info.channels = channels;
            info.sample_rate = 32000;
            info.format = ASIG_FORMAT_WAV | encodings[encoding];
            assert(asig_soundfile_format_is_valid(&info));
            assert(asig_soundfile_open(&file, path, ASIG_SOUNDFILE_WRITE, &info, NULL) == ASIG_OK);
            oversized_transfers(&file, 1);
            double samples[15];
            for (int i = 0; i < 15; i++)
            {
                samples[i] = ((i % 5) - 2) * .25;
            }

            size_t actual;
            assert(asig_soundfile_write_double(&file, samples, 5, &actual) == ASIG_OK && actual == 5);
            assert(asig_soundfile_close(&file) == ASIG_OK);
            memset(&info, 0, sizeof(info));
            assert(asig_soundfile_open(&file, path, ASIG_SOUNDFILE_READ, &info, NULL) == ASIG_OK);
            oversized_transfers(&file, 0);
            assert(info.channels == channels && info.frames == 5 && info.sample_rate == 32000);
            double output[18] = {0};
            assert(asig_soundfile_read_double(&file, output, 6, &actual) == ASIG_OK && actual == 5);
            for (int i = 0; i < 5 * channels; i++)
            {
                assert(fabs(output[i] - samples[i]) < .008);
            }

            assert(asig_soundfile_read_double(&file, output, 1, &actual) == ASIG_OK && actual == 0);
            int64_t position;
            assert(asig_soundfile_seek(&file, -2, SEEK_END, &position) == ASIG_OK && position == 3);
            assert(asig_soundfile_read_double(&file, output, 1, &actual) == ASIG_OK && actual == 1);
            assert(fabs(output[0] - samples[3 * channels]) < .008);
            assert(asig_soundfile_close(&file) == ASIG_OK);
            assert(asig_soundfile_close(&file) == ASIG_OK);
            remove(path);
        }
    }

    uint32_t format;
    const char *name;
    int count = 0;
    while (asig_soundfile_get_format(count, 0, &format, &name) == ASIG_OK)
    {
        assert(name && *name);
        count++;
    }

    assert(count >= 1);
}

static void prepare_player_file(void)
{
    asig_soundfile file = {0};
    asig_soundfile_info info = {0};
    info.channels = 2;
    info.sample_rate = 48000;
    info.format = ASIG_FORMAT_WAV | ASIG_FORMAT_FLOAT;
    assert(asig_soundfile_open(&file, "asig-test-player.wav", ASIG_SOUNDFILE_WRITE, &info, NULL) == ASIG_OK);
    double samples[38];
    for (int i = 0; i < 19; i++)
    {
        samples[2 * i] = i / 32.0;
        samples[2 * i + 1] = -i / 32.0;
    }

    size_t actual;
    assert(asig_soundfile_write_double(&file, samples, 19, &actual) == ASIG_OK && actual == 19);
    assert(asig_soundfile_close(&file) == ASIG_OK);
}

static void player_samples(void)
{
    prepare_player_file();
    asig_sf_player player;
    assert(asig_sf_player_init(&player, 48000, 7, "asig-test-player.wav", NULL) == ASIG_OK);
    assert(asig_sf_player_set_interp(&player, 1) == ASIG_OK);
    const asig_stream *first = asig_multi_output_get_output(&player.base, 0);
    const asig_stream *completion = asig_sf_player_get_completion(&player);
    asig_sf_player_play(&player);
    for (int block = 0; block < 3; block++)
    {
        assert(asig_sf_player_process(&player) == ASIG_OK);
        for (int i = 0; i < 7; i++)
        {
            int sample = block * 7 + i;
            asig_sample expected = sample < 19 ? (asig_sample)(sample / 32.0) : 0;
            assert(first->data[i] == expected);
            assert(player.base.outputs[1].data[i] == -expected);
            assert(completion->data[i] == (block == 2 && i == 0));
        }
    }

    assert(asig_sf_player_set_speed(&player, 0) == ASIG_OK);
    double position = player.pointer_pos;
    assert(asig_sf_player_process(&player) == ASIG_OK);
    assert(player.pointer_pos == position);
    for (int i = 0; i < 7; i++)
    {
        assert(first->data[i] == 0 && completion->data[i] == 0);
    }

    assert(asig_sf_player_set_speed(&player, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_sf_player_set_offset(&player, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_sf_player_set_interp(&player, 5) == ASIG_INVALID_ARGUMENT);
    assert(asig_sf_player_set_sound(&player, "missing-file.wav") != ASIG_OK);
    assert(player.pointer_pos == position);
    assert(asig_sf_player_set_sound(&player, "asig-test-player.wav") == ASIG_OK);
    assert(first == asig_multi_output_get_output(&player.base, 0));
    assert(completion == asig_sf_player_get_completion(&player));
    asig_sf_player_set_loop(&player, 1);
    asig_sf_player_set_speed(&player, 1000);
    asig_sf_player_play(&player);
    assert(asig_sf_player_process(&player) == ASIG_OK);
    for (int i = 0; i < 7; i++)
    {
        assert(first->data[i] == (asig_sample)(((i * 1000) % 19) / 32.0));
    }

    asig_sf_player_set_speed(&player, -1);
    asig_sf_player_play(&player);
    assert(asig_sf_player_process(&player) == ASIG_OK);
    assert(first->data[0] == (asig_sample)(17 / 32.0));
    asig_sample speed[7] = {1, -1, NAN, 0, 3, 4, 5};
    asig_stream source;
    asig_stream_init(&source, 7, speed, NULL, NULL);
    assert(asig_sf_player_set_speed_stream(&player, &source) == ASIG_OK);
    asig_sf_player_play(&player);
    assert(asig_sf_player_process(&player) == ASIG_OK && first->data[1] == (asig_sample)(1 / 32.0));
    speed[0] = NAN;
    position = player.pointer_pos;
    assert(asig_sf_player_process(&player) == ASIG_OK && player.pointer_pos == position);
    assert(first->data[1] == 0 && completion->data[0] == 0);
    asig_sf_player_destroy(&player);
    asig_sf_player_destroy(&player);
}

static void allocations(void)
{
    int succeeded = 0;
    for (int fail = 0; fail < 20 && !succeeded; fail++)
    {
        allocation_state state = {fail, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_sf_player player;
        asig_status status = asig_sf_player_init(&player, 48000, 7, "asig-test-player.wav", &allocator);
        if (status == ASIG_OK)
        {
            succeeded = 1;
            int calls = state.calls;
            asig_sf_player_set_loop(&player, 1);
            for (int block = 0; block < 50; block++)
            {
                assert(asig_sf_player_process(&player) == ASIG_OK);
            }

            assert(state.calls == calls);
        }
        else
        {
            assert(status == ASIG_OUT_OF_MEMORY);
        }

        asig_sf_player_destroy(&player);
        assert(state.live == 0);
    }

    assert(succeeded);
    remove("asig-test-player.wav");
}

/* Exercise the built-in parser directly even in a libsndfile-enabled build. */
static void malformed_chunks(void)
{
    const char *path = "asig-test-malformed.wav";
    unsigned char bytes[256];
    uint32_t random = 1234567;
    for (int trial = 0; trial < 2000; trial++)
    {
        size_t length = (size_t)(trial % 257);
        for (size_t i = 0; i < length; i++)
        {
            random ^= random << 13;
            random ^= random >> 17;
            random ^= random << 5;
            bytes[i] = (unsigned char)random;
        }

        if (length >= 12 && (trial & 1))
        {
            memcpy(bytes, "RIFF", 4);
            memcpy(bytes + 8, "WAVE", 4);
            uint32_t size = (uint32_t)length - 8;
            for (int i = 0; i < 4; i++)
            {
                bytes[4 + i] = (unsigned char)(size >> (8 * i));
            }
        }

        /* Mutate a valid PCM header too, so fuzzing reaches deeper than the magic check. */
        if (trial % 3 == 0 && length >= 52)
        {
            static const unsigned char seed[52] = {
                'R','I','F','F',44,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
                1,0,1,0,0x80,0xbb,0,0,0,0x77,1,0,2,0,16,0,'d','a','t','a',8,0,0,0
            };
            memcpy(bytes, seed, sizeof(seed));
            length = sizeof(seed);
            bytes[12 + ((random >> 16) % 40)] ^= (unsigned char)random;
        }

        FILE *out = fopen(path, "wb");
        assert(out);
        assert(fwrite(bytes, 1, length, out) == length);
        assert(fclose(out) == 0);
        asig_soundfile file = {0};
        file.allocator = asig_default_allocator();
        asig_status status = asig_wav_file_open(&file, path, ASIG_SOUNDFILE_READ);
        if (status == ASIG_OK)
        {
            assert(file.info.channels > 0 && file.info.frames >= 0);
            double samples[64];
            size_t requested = 64 / (size_t)file.info.channels;
            size_t actual;
            assert(asig_soundfile_read_double(&file, samples, requested, &actual) == ASIG_OK);
            assert(actual <= requested);
        }

        assert(asig_soundfile_close(&file) == ASIG_OK);
    }

    remove(path);
    if (!asig_soundfile_has_sndfile())
    {
        asig_soundfile file = {0};
        asig_soundfile_info info = {0};
        info.channels = 1;
        info.sample_rate = 48000;
        info.format = ASIG_FORMAT_AIFF | ASIG_FORMAT_PCM_16;
        FILE *out = fopen(path, "wb");
        assert(out && fwrite("sentinel", 1, 8, out) == 8 && fclose(out) == 0);
        assert(asig_soundfile_open(&file, path, ASIG_SOUNDFILE_WRITE, &info, NULL) == ASIG_UNSUPPORTED_FORMAT);
        out = fopen(path, "rb");
        assert(out && fread(bytes, 1, 8, out) == 8 && memcmp(bytes, "sentinel", 8) == 0);
        fclose(out);
        remove(path);
    }
}

/* Encode independent RIFF fixtures without using either backend writer. */
static void fixture_u32(FILE *file, uint32_t value)
{
    unsigned char bytes[4];
    for (int i = 0; i < 4; i++)
    {
        bytes[i] = (unsigned char)(value >> (i * 8));
    }

    assert(fwrite(bytes, 1, 4, file) == 4);
}

static void cue_metadata(void)
{
    const char *path = "asig-test-cues.wav";
    FILE *out = fopen(path, "wb");
    assert(out);
    /* Mono PCM16 header followed by 128 silent frames. */
    static const unsigned char header[44] = {
        'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
        1,0,1,0,0x80,0xbb,0,0,0,0x77,1,0,2,0,16,0,'d','a','t','a',0,1,0,0
    };
    assert(fwrite(header, 1, sizeof(header), out) == sizeof(header));
    for (int i = 0; i < 128; i++)
    {
        assert(fputc(0, out) == 0 && fputc(0, out) == 0);
    }

    assert(fwrite("cue ", 1, 4, out) == 4);
    fixture_u32(out, 4 + 128 * 24);
    fixture_u32(out, 128);
    for (uint32_t i = 0; i < 128; i++)
    {
        fixture_u32(out, i);
        fixture_u32(out, i);
        assert(fwrite("data", 1, 4, out) == 4);
        fixture_u32(out, 0);
        fixture_u32(out, 0);
        fixture_u32(out, i);
    }

    long end = ftell(out);
    assert(end > 0 && fseek(out, 4, SEEK_SET) == 0);
    fixture_u32(out, (uint32_t)end - 8);
    assert(fclose(out) == 0);
    asig_soundfile file = {0};
    asig_soundfile_info info = {0};
    assert(asig_soundfile_open(&file, path, ASIG_SOUNDFILE_READ, &info, NULL) == ASIG_OK);
    size_t count = 0;
    uint64_t offsets[128];
    assert(asig_soundfile_get_cues(&file, NULL, 0, &count) == ASIG_OK && count == 128);
    assert(asig_soundfile_get_cues(&file, offsets, 127, &count) == ASIG_INVALID_ARGUMENT);
    assert(asig_soundfile_get_cues(&file, offsets, 128, &count) == ASIG_OK && count == 128);
    for (size_t i = 0; i < count; i++)
    {
        assert(offsets[i] == i);
    }

    double sample = 1;
    assert(asig_soundfile_read_double(&file, &sample, 1, &count) == ASIG_OK && count == 1 && sample == 0);
    assert(asig_soundfile_close(&file) == ASIG_OK);
    remove(path);
}

/* A sparse POSIX fixture checks offsets above 2 GiB without allocating a huge payload. */
#ifndef _WIN32
static void sparse_chunk_offsets(void)
{
    const char *path = "asig-test-sparse.wav";
    FILE *out = fopen(path, "wb");
    assert(out);
    /* One PCM16 sample precedes a large unknown chunk and the format chunk. */
    static const unsigned char header[30] = {
        'R','I','F','F',0,0,0,0,'W','A','V','E','d','a','t','a',2,0,0,0,0,64,
        'J','U','N','K',0,0,0,128
    };
    assert(fwrite(header, 1, sizeof(header), out) == sizeof(header));
    off_t fmt_offset = (off_t)UINT32_C(0x80000000) + 30;
    assert(fseeko(out, fmt_offset, SEEK_SET) == 0);
    /* Standard 48 kHz mono PCM16 format chunk. */
    static const unsigned char fmt[24] = {
        'f','m','t',' ',16,0,0,0,1,0,1,0,0x80,0xbb,0,0,0,0x77,1,0,2,0,16,0
    };
    assert(fwrite(fmt, 1, sizeof(fmt), out) == sizeof(fmt));
    assert(fseeko(out, 4, SEEK_SET) == 0);
    fixture_u32(out, (uint32_t)(fmt_offset + sizeof(fmt) - 8));
    assert(fclose(out) == 0);
    asig_soundfile file = {0};
    file.allocator = asig_default_allocator();
    assert(asig_wav_file_open(&file, path, ASIG_SOUNDFILE_READ) == ASIG_OK);
    assert(file.info.frames == 1 && file.info.channels == 1);
    double sample = 0;
    size_t actual = 0;
    assert(asig_soundfile_read_double(&file, &sample, 1, &actual) == ASIG_OK && actual == 1 && sample == .5);
    assert(asig_soundfile_close(&file) == ASIG_OK);
    remove(path);
}
#endif // _WIN32

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "sf_player") == 0)
        {
            player_samples();

            return 0;
        }

        if (strcmp(argv[1], "sf_play") == 0)
        {
            player_samples();

            return 0;
        }

        return 1;
    }

    cue_metadata();
#ifndef _WIN32
    sparse_chunk_offsets();
#endif // _WIN32

    malformed_chunks();
    formats_and_frames();
    player_samples();
    allocations();
    puts("Soundfile frame I/O, encodings, seeking, playback, triggers and allocation failures passed.");

    return 0;
}
