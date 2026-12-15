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

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include "asig.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Write a deterministic stereo file for independent channel and region checks. */
static void write_fixture(const char * path)
{
    asig_soundfile file;
    asig_soundfile_info info;
    memset(&info, 0, sizeof(info));
    info.channels = 2;
    info.sample_rate = 1000;
    info.format = ASIG_FORMAT_WAV | ASIG_FORMAT_FLOAT;
    assert(asig_soundfile_open(&file, path, ASIG_SOUNDFILE_WRITE, &info, NULL) == ASIG_OK);
    float samples[256];
    for (size_t i = 0; i < 128; i++)
    {
        samples[2 * i] = (float)i / 128;
        samples[2 * i + 1] = -(float)i / 128;
    }

    size_t actual;
    for (int i = 0; i < 40; i++)
    {
        assert(asig_soundfile_write_float(&file, samples, 128, &actual) == ASIG_OK && actual == 128);
    }

    assert(asig_soundfile_close(&file) == ASIG_OK);
}

int main(void)
{
    const char * path = "asig-snd-table-test.wav";
    write_fixture(path);
    asig_snd_table table;
    assert(asig_snd_table_init(&table, 1000.5, NULL) == ASIG_OK);
    assert(table.host_rate == 1000.5 && table.storage.table.sampling_rate == 1000);
    asig_snd_table_destroy(&table);
    assert(asig_snd_table_init(&table, 1000, NULL) == ASIG_OK);
    asig_table * descriptor = &table.storage.table;
    assert(asig_snd_table_load(&table, path, 1, 0, .1) == ASIG_OK);
    assert(table.storage.table.size == 100);
    for (size_t i = 0; i < 100; i++)
    {
        assert(table.storage.table.data[i] == -(asig_sample)i / 128);
    }

    asig_sample before = table.storage.table.data[3];
    assert(asig_snd_table_load(&table, path, 2, 0, .1) == ASIG_INVALID_ARGUMENT);
    assert(table.storage.table.data[3] == before && table.storage.table.size == 100);
    assert(asig_snd_table_load(&table, "asig-missing-table-file", 0, 0, -1) != ASIG_OK);
    assert(table.storage.table.data[3] == before);
    assert(asig_snd_table_load(&table, path, 0, .03, .03) == ASIG_OK);
    assert(table.storage.table.size == 5090);
    assert(table.storage.table.data[0] == (asig_sample)30 / 128);

    assert(asig_snd_table_load(&table, path, 0, 0, 4) == ASIG_OK);
    assert(asig_snd_table_insert(&table, path, 1, 0, .1, .01, 1.5) == ASIG_OK);
    assert(&table.storage.table == descriptor && descriptor->size == 4080);
    assert(descriptor->data[1490] == (asig_sample)(1490 % 128) / 128);
    assert(descriptor->data[1500] == -(asig_sample)10 / 128);
    assert(descriptor->data[1590] == (asig_sample)(1510 % 128) / 128);
    assert(descriptor->data[4080] == descriptor->data[0]);

    assert(asig_snd_table_load(&table, path, 0, 0, 4) == ASIG_OK);
    assert(asig_snd_table_insert(&table, path, 1, 0, .1, 0, 1.5) == ASIG_OK);
    assert(descriptor->size == 4100);
    assert(descriptor->data[1500] == 0);
    assert(descriptor->data[1600] == (asig_sample)(1500 % 128) / 128);
    assert(asig_snd_table_insert(&table, path, 1, 0, .002, 10, .001) == ASIG_OK);
    for (size_t i = 0; i <= descriptor->size; i++)
    {
        assert(isfinite(descriptor->data[i]));
    }

    asig_sample envelope[10];
    assert(asig_snd_table_envelope(&table, envelope, 10) == ASIG_OK);
    assert(asig_snd_table_envelope(&table, envelope, 0) == ASIG_INVALID_ARGUMENT);
    asig_snd_table_destroy(&table);
    asig_snd_table_destroy(&table);
    assert(remove(path) == 0);
    puts("soundfile table tests passed");

    return 0;
}
