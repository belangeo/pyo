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

/* Observe sample trigger dispatch without Python. */
static int count_event(void *object)
{
    int *count = (int *)object;
    (*count)++;

    return 1;
}

int main(void)
{
    asig_server server;
    asig_sig input;
    asig_counter counter;
    asig_trig_linseg envelope;
    asig_iter iterator;
    asig_trig_func function;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 8, 2) == ASIG_OK);
    assert(asig_sig_init_from_server(&input, &server, NULL) == ASIG_OK);
    assert(asig_sig_set_value(&input, 1, NULL) == ASIG_OK);
    assert(asig_counter_init_from_server(&counter, &server, NULL) == ASIG_OK);
    assert(asig_counter_set_input(&counter, 0, &input.base.stream) == ASIG_OK);
    assert(asig_counter_configure(&counter, 0, 8, 0) == ASIG_OK);
    asig_counter_reset(&counter, 0, 1);
    assert(asig_trig_linseg_init_from_server(&envelope, &server, NULL) == ASIG_OK);
    assert(asig_trig_linseg_set_input(&envelope, 0, &counter.base.stream) == ASIG_OK);
    const asig_sample times[] = {0, .008}, targets[] = {0, 1};
    assert(asig_trig_linseg_set_points(&envelope, times, targets, 2) == ASIG_OK);
    assert(asig_iter_init_from_server(&iterator, &server, NULL) == ASIG_OK);
    assert(asig_iter_set_input(&iterator, 0, &counter.base.stream) == ASIG_OK);
    const asig_iter_value choices[] = {{.25, NULL}, {0, &envelope.base.stream}};
    assert(asig_iter_set_choice(&iterator, choices, 2) == ASIG_OK);
    assert(asig_trig_func_init_from_server(&function, &server, NULL) == ASIG_OK);
    assert(asig_trig_func_set_input(&function, 0, &counter.base.stream) == ASIG_OK);
    int events = 0;
    assert(asig_trig_func_set_callback(&function, count_event, &events) == ASIG_OK);
    asig_stream *streams[] = {&input.base.stream, &counter.base.stream, &envelope.base.stream,
                              &iterator.base.stream, &function.base.stream};
    for (int i = 0; i < 5; i++)
    {
        assert(asig_server_add(&server, streams[i]) == ASIG_OK);
        asig_stream_start(streams[i], 0, 0, 0, 0);
    }

    float output[16];
    for (int block = 0; block < 3; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    assert(events == 3 && counter.base.data[7] == 7);
    assert(isfinite(iterator.base.data[7]) && envelope.base.data[7] > 0);
    asig_trig_func_destroy(&function);
    asig_iter_destroy(&iterator);
    asig_trig_linseg_destroy(&envelope);
    asig_counter_destroy(&counter);
    asig_sig_destroy(&input);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);

    return 0;
}
