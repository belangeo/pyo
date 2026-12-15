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

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *path = "asig-marker-consumer.wav";
    asig_soundfile file;
    asig_soundfile_info info;
    memset(&file,0,sizeof(file));
    memset(&info,0,sizeof(info));
    info.sample_rate = 44100;
    info.channels = 2;
    info.format = ASIG_FORMAT_WAV | ASIG_FORMAT_FLOAT;
    assert(asig_soundfile_open(&file,path,ASIG_SOUNDFILE_WRITE,&info,NULL) == ASIG_OK);
    float data[256];
    for (int i = 0; i < 256; i++)
    {
        data[i] = (float)(sin(i*.05)*.2);
    }

    size_t actual = 0;
    assert(asig_soundfile_write_float(&file,data,128,&actual) == ASIG_OK && actual == 128);
    assert(asig_soundfile_close(&file) == ASIG_OK);
    asig_server server;
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,48000,7,2) == ASIG_OK);
    asig_sf_marker_shuffler shuffle;
    asig_sf_marker_looper loop;
    asig_sf_player player;
    assert(asig_sf_marker_shuffler_init_from_server(&shuffle,&server,path,NULL) == ASIG_OK);
    assert(asig_sf_marker_looper_init_from_server(&loop,&server,path,NULL) == ASIG_OK);
    assert(asig_sf_player_init_from_server(&player,&server,path,NULL) == ASIG_OK);
    assert(shuffle.markers_size == 1 && loop.markers_size == 1);
    uint32_t state = 123;
    assert(asig_sf_marker_shuffler_set_random_state(&shuffle,&state) == ASIG_OK);
    assert(asig_sf_marker_shuffler_set_random_type(&shuffle,8,.5) == ASIG_OK);
    asig_sf_marker_shuffle left;
    asig_sf_marker_loop right;
    asig_sf_play ordinary;
    assert(asig_sf_marker_shuffle_init(&left,48000,7,&shuffle,0,NULL) == ASIG_OK);
    assert(asig_sf_marker_loop_init(&right,48000,7,&loop,1,NULL) == ASIG_OK);
    assert(asig_sf_play_init(&ordinary,48000,7,&player,0,NULL) == ASIG_OK);
    asig_stream *streams[] = {
        &shuffle.base.stream,
        &loop.base.stream,
        &player.base.stream,
        &left.base.stream,
        &right.base.stream,
        &ordinary.base.stream,
    };
    for (size_t i = 0; i < sizeof(streams)/sizeof(*streams); i++)
    {
        assert(asig_server_add(&server,streams[i]) == ASIG_OK);
        asig_stream_start(streams[i],0,0,0,0);
    }

    float audio[14];
    for (int block = 0; block < 32; block++)
    {
        double speed = block < 8 ? -1 : block < 12 ? 0 : block < 24 ? 1 : 16;
        assert(asig_sf_marker_shuffler_set_speed(&shuffle,speed,NULL) == ASIG_OK);
        assert(asig_sf_marker_looper_set_speed(&loop,speed,NULL) == ASIG_OK);
        assert(asig_sf_marker_shuffler_prepare(&shuffle) == ASIG_OK);
        assert(asig_sf_marker_looper_prepare(&loop) == ASIG_OK);
        asig_server_process(&server,audio,NULL,NULL);
        assert(shuffle.last_status == ASIG_OK && loop.last_status == ASIG_OK);
        for (int i = 0; i < 7; i++)
        {
            assert(isfinite(left.base.data[i]) && isfinite(right.base.data[i]));
            assert(left.base.data[i] == shuffle.base.outputs[0].data[i]);
            assert(right.base.data[i] == loop.base.outputs[1].data[i]);
            assert(ordinary.base.data[i] == player.base.outputs[0].data[i]);
        }
    }

    asig_sf_play_destroy(&ordinary);
    asig_sf_marker_loop_destroy(&right);
    asig_sf_marker_shuffle_destroy(&left);
    asig_sf_player_destroy(&player);
    asig_sf_marker_looper_destroy(&loop);
    asig_sf_marker_shuffler_destroy(&shuffle);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
    assert(remove(path) == 0);

    return 0;
}
