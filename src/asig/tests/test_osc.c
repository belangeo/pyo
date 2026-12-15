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

#include "asig.h"
#include "osc.h"

#include <lo/lo.h>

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

static void numerical_and_network(void)
{
    asig_osc_receiver receiver;
    asig_osc_receive view;
    assert(asig_osc_receiver_init(&receiver, 48000, 7, 0, NULL) == ASIG_OK);
    assert(receiver.stream.data == NULL && !receiver.stream.active);
    assert(asig_osc_receiver_add_address(&receiver, "/control") == ASIG_OK);
    assert(asig_osc_receive_init(&view, 48000, 7, &receiver, "/control", NULL) == ASIG_OK);
    assert(asig_osc_receiver_set_value(&receiver, "/control", 1.23456789) == ASIG_OK);
    asig_sample reference = 0;
    asig_sample factor = (asig_sample)(1.0 / (.01 * 48000));
    for (int block = 0; block < 100; block++)
    {
        asig_osc_receive_process(&view);
        for (int i = 0; i < 7; i++)
        {
            reference = reference + ((asig_sample)1.23456789 - reference) * factor;
            assert(view.base.data[i] == reference);
        }
    }

    asig_osc_receive_set_interpolation(&view, 0);
    asig_osc_receive_process(&view);
    assert(view.base.data[0] == (asig_sample)1.23456789);
    char port[6];
    snprintf(port, sizeof(port), "%d", asig_osc_receiver_get_port(&receiver));
    lo_address destination = lo_address_new("127.0.0.1", port);
    assert(destination);
    assert(lo_send(destination, "/control", "f", .75) > 0);
    double latest = 0;
    for (int attempt = 0; attempt < 10000; attempt++)
    {
        assert(asig_osc_receiver_process(&receiver) == ASIG_OK);
        assert(asig_osc_receiver_get_value(&receiver, "/control", &latest) == ASIG_OK);
        if (latest == .75)
        {
            break;
        }
    }

    assert(latest == .75);
    assert(lo_send(destination, "/unknown", "d", 3.125) > 0);
    for (int attempt = 0; attempt < 10000; attempt++)
    {
        assert(asig_osc_receiver_process(&receiver) == ASIG_OK);
        if (asig_osc_receiver_get_value(&receiver, "/unknown", &latest) == ASIG_OK)
        {
            break;
        }
    }

    assert(latest == 3.125);
    asig_object_set_mul(&view.base, 2);
    asig_object_set_add(&view.base, .1);
    asig_osc_receive_process(&view);
    assert(fabs(view.base.data[0] - 1.6) < 1e-6);
    assert(asig_osc_receiver_del_address(&receiver, "/control") == ASIG_OK);
    asig_osc_receive_process(&view);
    assert(fabs(view.base.data[0] - .1) < 1e-6);
    assert(asig_osc_receiver_add_address(&receiver, "/control") == ASIG_OK);
    asig_osc_receive_process(&view);
    assert(fabs(view.base.data[0] - .1) < 1e-6);
    assert(asig_osc_receiver_set_value(&receiver, "bad", 1) == ASIG_INVALID_ARGUMENT);
    lo_address_free(destination);
    asig_osc_receive_destroy(&view);
    asig_osc_receiver_destroy(&receiver);
    asig_osc_receiver_destroy(&receiver);
}

static void allocation_failures(void)
{
    asig_osc_receiver receiver;
    allocation_state receiver_state = {0, 0, 0};
    asig_allocator allocator = {&receiver_state, allocate, resize, release};
    assert(asig_osc_receiver_init(&receiver, 48000, 7, 0, &allocator) == ASIG_OK);
    assert(asig_osc_receiver_add_address(&receiver, "/a") == ASIG_OUT_OF_MEMORY);
    assert(!receiver.addresses && !receiver_state.live);
    receiver_state.remaining = 1;
    assert(asig_osc_receiver_add_address(&receiver, "/a") == ASIG_OK);
    int calls = receiver_state.calls;
    assert(asig_osc_receiver_set_value(&receiver, "/a", 2) == ASIG_OK);
    assert(receiver_state.calls == calls);
    for (int failure = 0; failure < 3; failure++)
    {
        allocation_state state = {failure, 0, 0};
        allocator = (asig_allocator){&state, allocate, resize, release};
        asig_osc_receive view;
        asig_status status = asig_osc_receive_init(&view, 48000, 7, &receiver, "/a", &allocator);
        assert(status == (failure < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        if (status == ASIG_OK)
        {
            calls = state.calls;
            for (int block = 0; block < 100; block++)
            {
                asig_osc_receive_process(&view);
            }

            assert(state.calls == calls);
        }

        asig_osc_receive_destroy(&view);
        assert(state.live == 0);
    }

    asig_osc_receive invalid;
    assert(asig_osc_receive_init(&invalid, 48000, 8, &receiver, "/a", NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_receive_destroy(&invalid);
    asig_osc_receiver_destroy(&receiver);
    assert(receiver_state.live == 0);
    assert(asig_osc_receiver_init(&receiver, 48000, 7, 65536, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_receiver_destroy(&receiver);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "osc_receiver") == 0)
        {
            numerical_and_network();

            return 0;
        }

        if (strcmp(argv[1], "osc_receive") == 0)
        {
            numerical_and_network();

            return 0;
        }

        return 1;
    }

    numerical_and_network();
    allocation_failures();
    puts("OSC smoothing, local UDP transport, ownership and allocation checks passed.");

    return 0;
}
