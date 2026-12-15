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

#include <asig.h>
#include <soundfile.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    asig_server server;
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,8000,7,2) == ASIG_OK);
    asig_sine source;
    assert(asig_sine_init_from_server(&source,&server,NULL) == ASIG_OK);
    asig_object_set_mul(&source.base,.25);
    const asig_stream *inputs[] = {&source.base.stream,&source.base.stream,&source.base.stream};
    asig_sample values[] = {.1,.7,.3};
    int64_t times[] = {0,4};
    asig_record recorder;
    asig_control_rec capture;
    asig_notein_rec changes;
    asig_control_read control;
    asig_notein_read notes;
    assert(asig_record_init_from_server(&recorder,&server,2,3,inputs,3,NULL) == ASIG_OK);
    assert(asig_control_rec_init_from_server(&capture,&server,&source.base.stream,1000,0,NULL) == ASIG_OK);
    assert(asig_notein_rec_init_from_server(&changes,&server,&source.base.stream,&source.base.stream,NULL) == ASIG_OK);
    assert(asig_control_read_init_from_server(&control,&server,values,3,1000,1,4,NULL) == ASIG_OK);
    assert(asig_notein_read_init_from_server(&notes,&server,values,3,times,2,1,NULL) == ASIG_OK);
    asig_stream *streams[] = {
        &source.base.stream,
        &recorder.base.stream,
        &capture.base.stream,
        &changes.base.stream,
        &control.base.stream,
        &notes.base.stream,
    };
    for (size_t i = 0; i < sizeof(streams)/sizeof(*streams); i++)
    {
        assert(asig_server_add(&server,streams[i]) == ASIG_OK);
        asig_stream_start(streams[i],0,0,0,0);
    }

    asig_soundfile file;
    asig_soundfile_info info;
    memset(&file,0,sizeof(file));
    memset(&info,0,sizeof(info));
    info.sample_rate = 8000;
    info.channels = 2;
    info.format = ASIG_FORMAT_WAV | ASIG_FORMAT_FLOAT;
    const char *path = "asig_record_consumer.wav";
    assert(asig_soundfile_open(&file,path,ASIG_SOUNDFILE_WRITE,&info,NULL) == ASIG_OK);
    float output[14];
    size_t written = 0;
    for (int block = 0; block < 10; block++)
    {
        assert(asig_control_rec_prepare(&capture) == ASIG_OK);
        assert(asig_notein_rec_prepare(&changes) == ASIG_OK);
        asig_server_process(&server,output,NULL,NULL);
        size_t items = 0;
        const asig_sample *chunk = asig_record_get_chunk(&recorder,&items);
        if (chunk)
        {
            for (size_t i = 0; i < items/2; i++)
            {
                assert(chunk[2*i] == 2*chunk[2*i+1]);
            }

            size_t actual = 0;
#ifdef ASIG_USE_DOUBLE
            assert(asig_soundfile_write_double(&file,chunk,items/2,&actual) == ASIG_OK);
#else
            assert(asig_soundfile_write_float(&file,chunk,items/2,&actual) == ASIG_OK);
#endif // ASIG_USE_DOUBLE
            assert(actual == items/2);
            written += actual;
        }
    }

    assert(written == 63);
    assert(capture.count > 0 && changes.count > 0);
    assert(asig_control_read_get_trigger(&control)->bufsize == 7);
    assert(asig_notein_read_get_trigger(&notes)->bufsize == 7);
    assert(asig_soundfile_close(&file) == ASIG_OK);
    assert(asig_soundfile_open(&file,path,ASIG_SOUNDFILE_READ,&info,NULL) == ASIG_OK);
    assert(info.frames == 63 && info.channels == 2);
    assert(asig_soundfile_close(&file) == ASIG_OK);
    assert(remove(path) == 0);
    asig_notein_read_destroy(&notes);
    asig_control_read_destroy(&control);
    asig_notein_rec_destroy(&changes);
    asig_control_rec_destroy(&capture);
    asig_record_destroy(&recorder);
    asig_sine_destroy(&source);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);

    return 0;
}
