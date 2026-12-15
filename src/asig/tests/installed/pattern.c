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

/* Count synchronous native events without Python or optional backends. */
static void count_event(void *object, int offset)
{
    int *count = (int *)object;
    assert(offset >= 0 && offset < 7);
    (*count)++;
}

static void count_value(void *object, int value, int offset)
{
    assert(value == 0 && offset == 0);
    count_event(object,offset);
}

int main(void)
{
    asig_sample samples[7] = {0};
    asig_stream source;
    asig_stream_init(&source,7,samples,NULL,NULL);
    asig_server server;
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,8000,7,2) == ASIG_OK);
    asig_pattern pattern;
    asig_score score;
    asig_call_after after;
    asig_call_always always;
    int counts[4] = {0};
    assert(asig_pattern_init_from_server(&pattern,&server,0,count_event,&counts[0],NULL) == ASIG_OK);
    assert(asig_score_init_from_server(&score,&server,&source,count_value,&counts[1],NULL) == ASIG_OK);
    assert(asig_call_after_init_from_server(&after,&server,0,count_event,&counts[2],NULL) == ASIG_OK);
    assert(asig_call_always_init_from_server(&always,&server,count_event,&counts[3],NULL) == ASIG_OK);
    asig_stream *streams[] = {&pattern.base.stream,&score.base.stream,&after.base.stream,&always.base.stream};
    for (int i = 0; i < 4; i++)
    {
        assert(asig_server_add(&server,streams[i]) == ASIG_OK);
        asig_stream_start(streams[i],0,0,0,0);
    }

    float output[14];
    for (int i = 0; i < 3; i++)
    {
        asig_server_process(&server,output,NULL,NULL);
        for (int j = 0; j < 14; j++)
        {
            assert(output[j] == 0);
        }
    }

    assert(counts[0] == 21 && counts[1] == 1 && counts[2] == 1 && counts[3] == 3);
    asig_pattern_destroy(&pattern);
    asig_score_destroy(&score);
    asig_call_after_destroy(&after);
    asig_call_always_destroy(&always);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);

    return 0;
}
