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

int main(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 8, 2) == ASIG_OK);
    asig_sig input;
    assert(asig_sig_init_from_server(&input, &server, NULL) == ASIG_OK);
    assert(asig_sig_set_value(&input, .5, NULL) == ASIG_OK);
    asig_new_table destination;
    assert(asig_new_table_init(&destination, .001, 8000, 0, NULL) == ASIG_OK);
    asig_table_rec recorder;
    assert(asig_table_rec_init(&recorder, 8000, 8, &destination.storage.table, &input.base.stream, 0, NULL) == ASIG_OK);
    asig_table_rec_time_stream position;
    assert(asig_table_rec_time_stream_init(&position, 8000, 8, &recorder, NULL) == ASIG_OK);
    asig_stream * streams[] = {&input.base.stream, &recorder.base.stream, &position.base.stream};
    for (int i = 0; i < 3; i++)
    {
        assert(asig_server_add(&server, streams[i]) == ASIG_OK);
        asig_stream_start(streams[i], 0, 0, 0, 0);
    }

    float output[16];
    asig_server_process(&server, output, NULL, NULL);
    assert(destination.storage.table.data[7] == .5 && position.base.data[7] == 7);
    asig_server_process(&server, output, NULL, NULL);
    assert(recorder.triggers[0] == 1);
    asig_table_rec_time_stream_destroy(&position);
    asig_table_rec_destroy(&recorder);
    asig_sig_destroy(&input);
    asig_new_table_destroy(&destination);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);

    asig_harm_table wave;
    const asig_sample amplitudes[] = {1, .25};
    assert(asig_harm_table_init(&wave, 64, 8000, NULL) == ASIG_OK);
    assert(asig_harm_table_generate(&wave, amplitudes, 2) == ASIG_OK);
    asig_harm_table_destroy(&wave);

    return 0;
}
