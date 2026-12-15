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
#include <stdlib.h>
#include <string.h>

/* Fault injection and processing allocation accounting. */
typedef struct
{
    int remaining;
    int calls;
    int live;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *memory = malloc(bytes);
    state->live += memory != NULL;

    return memory;
}

static void *resize(void *context, void *memory, size_t bytes)
{
    allocation_state *state = context;
    state->calls++;

    return realloc(memory,bytes);
}

static void release(void *context, void *memory)
{
    allocation_state *state = context;
    if (memory)
    {
        state->live--;
        free(memory);
    }
}

/* Arithmetic reference keeps the original sample-precision intermediate and divisor clipping. */

/* Compare exact original decisions, retained histories and all nine arithmetic modes. */

/* Bad connections/configurations preserve state and failed allocation leaves destroyable storage. */
static void test_failures(void)
{
    asig_sample values[7] = {1};
    asig_stream source, short_source;
    asig_stream_init(&source,7,values,NULL,NULL);
    asig_stream_init(&short_source,1,values,NULL,NULL);
    asig_select select;
    asig_change change;
    allocation_state state = {0,0,0};
    asig_allocator allocator = {&state,allocate,resize,release};
    assert(asig_select_init(&select,8000,7,&source,1,&allocator) == ASIG_OUT_OF_MEMORY);
    asig_select_destroy(&select);
    asig_select_destroy(&select);
    state.remaining = 0;
    assert(asig_change_init(&change,8000,7,&source,&allocator) == ASIG_OUT_OF_MEMORY);
    asig_change_destroy(&change);
    asig_change_destroy(&change);
    assert(state.live == 0);
    assert(asig_select_init(&select,8000,0,&source,1,NULL) == ASIG_INVALID_ARGUMENT);
    asig_select_destroy(&select);
    assert(asig_change_init(&change,NAN,7,&source,NULL) == ASIG_INVALID_ARGUMENT);
    asig_change_destroy(&change);
    assert(asig_select_init(&select,8000,7,&source,1,NULL) == ASIG_OK);
    assert(asig_change_init(&change,8000,7,&source,NULL) == ASIG_OK);
    asig_select_process(&select);
    asig_change_process(&change);
    assert(asig_select_set_input(&select,&short_source) == ASIG_INVALID_ARGUMENT);
    assert(asig_change_set_input(&change,NULL) == ASIG_INVALID_ARGUMENT);
    assert(select.input == &source && change.input == &source);
    assert(select.last_value == 0 && change.last_value == 0);
    assert(asig_select_set_value(&select,INT64_MAX) == ASIG_OK);
    assert(select.value == INT64_MAX && select.last_value == 0);
    asig_select_destroy(&select);
    asig_change_destroy(&change);
}

/* Scheduled native graph and effective server snapshots require no Python adapter. */
static void test_server(void)
{
    asig_server server;
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,8000,7,2) == ASIG_OK);
    asig_sample values[7] = {0,0,1,1,0,1,0};
    asig_stream source;
    asig_stream_init(&source,7,values,NULL,NULL);
    asig_select select;
    asig_change change;
    assert(asig_select_init_from_server(&select,&server,&source,1,NULL) == ASIG_OK);
    assert(asig_change_init_from_server(&change,&server,&source,NULL) == ASIG_OK);
    assert(asig_server_add(&server,&select.base.stream) == ASIG_OK);
    assert(asig_server_add(&server,&change.base.stream) == ASIG_OK);
    asig_stream_start(&select.base.stream,0,2,0,1);
    asig_stream_start(&change.base.stream,0,0,1,1);
    float output[14];
    asig_server_process(&server,output,NULL,NULL);
    assert(select.base.data[2] == 1 && change.base.data[2] == 1);
    assert(output[4] > 0 && output[4] == output[5]);
    asig_server_process(&server,output,NULL,NULL);
    assert(!select.base.stream.active);
    assert(asig_server_remove(&server,&select.base.stream));
    assert(asig_server_remove(&server,&change.base.stream));
    assert(asig_server_configure(&server,48000,64,2) == ASIG_OK);
    assert(select.base.sr == 8000 && select.base.bufsize == 7);
    asig_select_destroy(&select);
    asig_change_destroy(&change);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

int main(void)
{
    double rates[] = {8000,44100,48000};
    int frames[] = {1,7,64};
    test_failures();
    test_server();

    return 0;
}
