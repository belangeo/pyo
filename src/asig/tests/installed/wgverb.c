/*
 * SPDX-License-Identifier: ISC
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

int main(void)
{
    asig_server server;
    asig_sig input;
    asig_wg_verb mono;
    asig_st_reverb stereo;
    asig_st_rev left, right;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 64, 2) == ASIG_OK);
    assert(asig_sig_init_from_server(&input, &server, NULL) == ASIG_OK);
    assert(asig_sig_set_value(&input, .2, NULL) == ASIG_OK);
    assert(asig_wg_verb_init_from_server(&mono, &server, NULL) == ASIG_OK);
    assert(asig_wg_verb_set_input(&mono, 0, &input.base.stream) == ASIG_OK);
    assert(asig_st_reverb_init_from_server(&stereo, &server, NULL) == ASIG_OK);
    assert(asig_st_reverb_set_input(&stereo, 0, &mono.base.stream) == ASIG_OK);
    assert(asig_st_rev_init_from_server(&left, &server, &stereo, 0, NULL) == ASIG_OK);
    assert(asig_st_rev_init_from_server(&right, &server, &stereo, 1, NULL) == ASIG_OK);
    uint32_t shared = 731;
    asig_wg_verb_set_random_state(&mono, &shared);
    asig_st_reverb_set_random_state(&stereo, &shared);
    asig_stream *streams[] = {&input.base.stream, &mono.base.stream, &stereo.base.stream,
                              &left.base.stream, &right.base.stream};
    for (int i = 0; i < 5; i++)
    {
        assert(asig_server_add(&server, streams[i]) == ASIG_OK);
        asig_stream_start(streams[i], 0, 0, 0, 0);
    }

    float output[128];
    for (int block = 0; block < 40; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(isfinite(left.base.data[63]) && left.base.data[63] != 0);
    assert(isfinite(right.base.data[63]) && right.base.data[63] != 0);
    assert(asig_st_reverb_set_room_size(&stereo, 4) == ASIG_OK);
    assert(asig_st_reverb_set_first_ref_gain(&stereo, -6) == ASIG_OK);
    asig_wg_verb_reset(&mono);
    asig_st_reverb_reset(&stereo);
    asig_st_rev_destroy(&left);
    asig_st_rev_destroy(&right);
    asig_st_reverb_destroy(&stereo);
    asig_wg_verb_destroy(&mono);
    asig_sig_destroy(&input);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);

    return 0;
}
