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

/* Received-message trace copies borrowed data before native polling returns. */
typedef struct
{
    int count;
    char types[64];
    int64_t integers[32];
    double number;
    char text[64];
    unsigned char blob[16];
    size_t blob_size;
    uint8_t midi[4];
    uint32_t character;
    asig_osc_data_receive *receiver;
    int destroy;
    int edit;
} message_trace;

static void typed_callback(void *object, const char *path, const asig_osc_value *values, size_t count)
{
    message_trace *trace = object;
    assert(path[0] == '/');
    trace->count++;
    for (size_t i = 0; i < count; i++)
    {
        trace->types[i] = (char)values[i].type;
        switch (values[i].type)
        {
            case ASIG_OSC_INT32:
                trace->integers[trace->count - 1] = values[i].value.int32_value;
                break;
            case ASIG_OSC_INT64:
                trace->integers[trace->count - 1] = values[i].value.int64_value;
                break;
            case ASIG_OSC_FLOAT:
                trace->number = values[i].value.float_value;
                break;
            case ASIG_OSC_DOUBLE:
                trace->number = values[i].value.double_value;
                break;
            case ASIG_OSC_STRING:
                snprintf(trace->text, sizeof(trace->text), "%s", values[i].value.string_value);
                break;
            case ASIG_OSC_CHAR:
                trace->character = values[i].value.character;
                break;
            case ASIG_OSC_BLOB:
                assert(values[i].value.blob.size <= sizeof(trace->blob));
                trace->blob_size = values[i].value.blob.size;
                memcpy(trace->blob, values[i].value.blob.data, trace->blob_size);
                break;
            case ASIG_OSC_MIDI:
                memcpy(trace->midi, values[i].value.midi, 4);
                break;
            case ASIG_OSC_TRUE:
            case ASIG_OSC_FALSE:
            case ASIG_OSC_NIL:
                break;
        }
    }

    trace->types[count] = 0;
    if (trace->receiver)
    {
        assert(asig_osc_data_receive_process(trace->receiver) == ASIG_INVALID_ARGUMENT);
        if (trace->edit)
        {
            const char *patterns[] = {"/changed"};
            assert(asig_osc_data_receive_set_patterns(trace->receiver, patterns, 1) == ASIG_OK);
        }

        if (trace->destroy)
        {
            asig_osc_data_receive_destroy(trace->receiver);
        }
    }
}

static lo_address destination(int port)
{
    char service[6];
    snprintf(service, sizeof(service), "%d", port);

    return lo_address_new("127.0.0.1", service);
}

static void near_value(asig_sample actual, asig_sample expected)
{
#ifdef ASIG_USE_DOUBLE
    assert(fabs(actual - expected) < 1e-12 * (1 + fabs(expected)));
#else
    assert(fabs(actual - expected) < 2e-6 * (1 + fabs(expected)));
#endif // ASIG_USE_DOUBLE
}

static int scalar_wire(const char *path, const char *types, lo_arg **args, int argc, lo_message message, void *object)
{
    message_trace *trace = object;
    (void)message;
    assert(strcmp(path, "/scalar") == 0 && argc == 1 && strcmp(types, "f") == 0);
    float number;
    memcpy(&number, args[0], sizeof(number));
    trace->number = number;
    trace->count++;

    return 0;
}

static void test_scalar_sender(void)
{
    lo_server socket = lo_server_new(NULL, NULL);
    assert(socket);
    message_trace trace = {0};
    assert(lo_server_add_method(socket, NULL, NULL, scalar_wire, &trace));
    asig_sample data[7] = {.123456789123, .9};
    asig_stream source;
    asig_stream_init(&source, 7, data, NULL, NULL);
    allocation_state state = {-1, 0, 0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_osc_send self;
    assert(asig_osc_send_init(&self, 48000, 7, &source, "127.0.0.1", lo_server_get_port(socket), "/scalar", &allocator)
           == ASIG_OK);
    assert(asig_osc_send_set_buffer_rate(&self, 3) == ASIG_OK);
    int calls = state.calls;
    for (int block = 0; block < 12; block++)
    {
        assert(asig_osc_send_process(&self) == ASIG_OK);
        while (lo_server_recv_noblock(socket, 0) > 0)
        {
        }

        assert(trace.count == (block + 1) / 3);
    }

    assert(trace.number == (double)(float)data[0]);
    assert(state.calls == calls && self.count == 0);
    assert(asig_osc_send_set_buffer_rate(&self, 0) == ASIG_INVALID_ARGUMENT);
    asig_stream short_source;
    asig_stream_init(&short_source, 1, data, NULL, NULL);
    assert(asig_osc_send_set_input(&self, &short_source) == ASIG_INVALID_ARGUMENT);
    assert(self.input == &source && self.buffer_rate == 3);
    asig_osc_send_destroy(&self);
    asig_osc_send_destroy(&self);
    assert(state.live == 0);
    lo_server_free(socket);
}

/* Independent original one-pole recurrence and arithmetic across every component/mode. */
static void test_list_reference(double sample_rate, int frames)
{
    allocation_state state = {-1, 0, 0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_osc_list_receiver producer;
    assert(asig_osc_list_receiver_init(&producer, sample_rate, frames, 0, 3, &allocator) == ASIG_OK);
    assert(asig_osc_list_receiver_add_address(&producer, "/vector") == ASIG_OK);
    asig_osc_list_receive views[3];
    asig_sample reference[3] = {0};
    asig_sample controls[64];
    asig_stream control;
    asig_stream_init(&control, frames, controls, NULL, NULL);
    for (int i = 0; i < 3; i++)
    {
        assert(asig_osc_list_receive_init(&views[i], sample_rate, frames, &producer, "/vector", i, &allocator)
               == ASIG_OK);
    }

    int calls = state.calls;
    asig_sample factor = 1. / (.01 * sample_rate);
    for (int block = 0; block < 90; block++)
    {
        double values[] = {sin(block * .03), cos(block * .07), .333333333333 + block * .001};
        assert(asig_osc_list_receiver_set_values(&producer, "/vector", values) == ASIG_OK);
        for (int j = 0; j < frames; j++)
        {
            controls[j] = j % 3 == 0 ? 0 : .2 + j * .001;
        }

        int mul_mode = block % 3, add_mode = block / 3 % 3;
        for (int component = 0; component < 3; component++)
        {
            asig_object *base = &views[component].base;
            if (!mul_mode)
            {
                asig_object_set_mul(base, .7);
            }
            else if (mul_mode == 1)
            {
                asig_object_set_mul_stream(base, &control);
            }
            else
            {
                asig_object_set_div_stream(base, &control);
            }

            if (!add_mode)
            {
                asig_object_set_add(base, .01);
            }
            else if (add_mode == 1)
            {
                asig_object_set_add_stream(base, &control);
            }
            else
            {
                asig_object_set_sub_stream(base, &control);
            }

            asig_osc_list_receive_set_interpolation(&views[component], block / 15 % 2);
            asig_osc_list_receive_process(&views[component]);
            asig_sample target = values[component];
            for (int j = 0; j < frames; j++)
            {
                reference[component] = block / 15 % 2 ?
                    reference[component] + (target - reference[component]) * factor : target;
                asig_sample scale = mul_mode ? controls[j] : (asig_sample).7;
                if (mul_mode == 2 && scale < .00001 && scale > -.00001)
                {
                    scale = .00001;
                }

                asig_sample addition = add_mode ? controls[j] : (asig_sample).01;
                asig_sample expected = mul_mode == 2 ? reference[component] / scale : scale * reference[component];
                expected = add_mode == 2 ? expected - addition : expected + addition;
                near_value(base->data[j], expected);
            }
        }

        assert(state.calls == calls);
    }

    assert(asig_osc_list_receiver_del_address(&producer, "/vector") == ASIG_OK);
    for (int i = 0; i < 3; i++)
    {
        asig_osc_list_receive_set_interpolation(&views[i], 0);
        asig_object_set_mul(&views[i].base, 1);
        asig_object_set_add(&views[i].base, 0);
        asig_osc_list_receive_process(&views[i]);
        assert(views[i].base.data[0] == 0);
        asig_osc_list_receive_destroy(&views[i]);
        asig_osc_list_receive_destroy(&views[i]);
    }

    asig_osc_list_receiver_destroy(&producer);
    assert(state.live == 0);
}

static void test_list_wire_filter(void)
{
    asig_osc_list_receiver self;
    assert(asig_osc_list_receiver_init(&self, 48000, 7, 0, 2, NULL) == ASIG_OK);
    assert(asig_osc_list_receiver_add_address(&self, "/a") == ASIG_OK);
    lo_address target = destination(asig_osc_list_receiver_get_port(&self));
#ifdef ASIG_USE_DOUBLE
    assert(lo_send(target, "/a", "ff", .2, .4) >= 0);
#else
    assert(lo_send(target, "/a", "dd", .2, .4) >= 0);
#endif // ASIG_USE_DOUBLE
    assert(asig_osc_list_receiver_process(&self) == ASIG_OK);
    double value;
    assert(asig_osc_list_receiver_get_value(&self, "/a", 0, &value) == ASIG_OK && value == 0);
#ifdef ASIG_USE_DOUBLE
    assert(lo_send(target, "/a", "dds", .2, .4, "ignored extra") >= 0);
#else
    assert(lo_send(target, "/a", "ffs", .2, .4, "ignored extra") >= 0);
#endif // ASIG_USE_DOUBLE
    assert(asig_osc_list_receiver_process(&self) == ASIG_OK);
    assert(asig_osc_list_receiver_get_value(&self, "/a", 1, &value) == ASIG_OK);
    assert(value == (double)(asig_sample).4);
    assert(lo_send(target, "/a", "ii", 7, 9) >= 0);
    assert(asig_osc_list_receiver_process(&self) == ASIG_OK);
    assert(asig_osc_list_receiver_get_value(&self, "/a", 1, &value) == ASIG_OK);
    assert(value == (double)(asig_sample).4);
    lo_address_free(target);
    asig_osc_list_receiver_destroy(&self);
}

/* Mutable deferred owner and paired retention accounting, independent of Python. */
typedef struct
{
    int value;
    int retained;
    int released;
    asig_osc_data_send *sender;
    int destroy;
} deferred_owner;

static void retain_owner(void *object)
{
    deferred_owner *owner = object;
    owner->retained++;
}

static void release_owner(void *object)
{
    deferred_owner *owner = object;
    owner->released++;
}

static asig_status prepare_owner(void *object, asig_osc_message *message)
{
    deferred_owner *owner = object;
    asig_osc_value value = {0};
    value.type = ASIG_OSC_INT32;
    value.value.int32_value = owner->value;
    if (owner->destroy)
    {
        asig_osc_data_send_destroy(owner->sender);
    }

    return asig_osc_message_set(message, &value, 1);
}

static void test_typed_queue_and_lifetimes(void)
{
    message_trace trace = {0};
    const char *patterns[] = {"/data/*", "/data/value"};
    allocation_state state = {-1, 0, 0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_osc_data_receive receiver;
    assert(asig_osc_data_receive_init(&receiver, 48000, 7, 0, patterns, 2, typed_callback, NULL, &trace, &allocator)
           == ASIG_OK);
    trace.receiver = &receiver;
    asig_osc_data_send sender;
    assert(asig_osc_data_send_init(&sender, 48000, 7, "i", "127.0.0.1",
                                  asig_osc_data_receive_get_port(&receiver), "/data/value", &allocator) == ASIG_OK);
    deferred_owner first = {1, 0, 0, &sender, 0}, second = {2, 0, 0, &sender, 0};
    assert(asig_osc_data_send_enqueue_deferred(&sender, &first, prepare_owner, retain_owner, release_owner) == ASIG_OK);
    assert(asig_osc_data_send_enqueue_deferred(&sender, &second, prepare_owner, retain_owner, release_owner) == ASIG_OK);
    assert(asig_osc_data_send_pending_object(&sender, 0) == &second);
    assert(sender.pending_count == 2 && trace.count == 0);
    first.value = 9;
    assert(asig_osc_data_send_process(&sender) == ASIG_OK);
    assert(asig_osc_data_receive_process(&receiver) == ASIG_OK);
    assert(trace.count == 2 && trace.integers[0] == 2 && trace.integers[1] == 9);
    assert(first.retained == 1 && first.released == 1 && second.retained == 1 && second.released == 1);
    deferred_owner canceled = {3, 0, 0, &sender, 1};
    assert(asig_osc_data_send_enqueue_deferred(&sender, &canceled, prepare_owner, retain_owner, release_owner) == ASIG_OK);
    assert(asig_osc_data_send_process(&sender) == ASIG_OK);
    assert(!sender.handle && canceled.released == 1);
    asig_osc_data_send_destroy(&sender);
    lo_address target = destination(asig_osc_data_receive_get_port(&receiver));
    trace.edit = 1;
    assert(lo_send(target, "/data/value", "i", 11) >= 0);
    assert(lo_send(target, "/changed", "i", 12) >= 0);
    assert(asig_osc_data_receive_process(&receiver) == ASIG_OK);
    assert(trace.count == 4 && trace.integers[2] == 11 && trace.integers[3] == 12);
    trace.destroy = 1;
    assert(lo_send(target, "/changed", "i", 13) >= 0);
    assert(asig_osc_data_receive_process(&receiver) == ASIG_OK);
    assert(!receiver.handle && trace.count == 5);
    lo_address_free(target);
    asig_osc_data_receive_destroy(&receiver);
    assert(state.live == 0);
}

static void test_message_and_full_width_payloads(void)
{
    asig_osc_value values[10] = {0};
    values[0].type = ASIG_OSC_INT64;
    values[0].value.int64_value = INT64_C(0x123456789ABCDEF);
    values[1].type = ASIG_OSC_FLOAT;
    values[1].value.float_value = .25f;
    values[2].type = ASIG_OSC_DOUBLE;
    values[2].value.double_value = .75;
    values[3].type = ASIG_OSC_STRING;
    values[3].value.string_value = "copied string";
    unsigned char bytes[] = {0, 127, 128, 255};
    values[4].type = ASIG_OSC_BLOB;
    values[4].value.blob = (asig_osc_blob){bytes, sizeof(bytes)};
    values[5].type = ASIG_OSC_MIDI;
    values[5].value.midi[1] = 144;
    values[5].value.midi[2] = 60;
    values[5].value.midi[3] = 100;
    values[6].type = ASIG_OSC_CHAR;
    values[6].value.character = 'Z';
    values[7].type = ASIG_OSC_TRUE;
    values[8].type = ASIG_OSC_FALSE;
    values[9].type = ASIG_OSC_NIL;
    const char *patterns[] = {"/payload"};
    message_trace trace = {0};
    asig_osc_data_receive receiver;
    assert(asig_osc_data_receive_init(&receiver, 48000, 7, 0, patterns, 1, typed_callback, NULL, &trace, NULL)
           == ASIG_OK);
    asig_osc_data_send sender;
    assert(asig_osc_data_send_init(&sender, 48000, 7, "hfdsbmcTFN", "127.0.0.1",
                                  asig_osc_data_receive_get_port(&receiver), "/payload", NULL) == ASIG_OK);
    assert(asig_osc_data_send_enqueue_values(&sender, values, 10) == ASIG_OK);
    bytes[0] = 9;
    values[0].value.int64_value = 0;
    assert(asig_osc_data_send_process(&sender) == ASIG_OK);
    assert(asig_osc_data_receive_process(&receiver) == ASIG_OK);
    assert(trace.count == 1 && strcmp(trace.types, "hfdsbmcTFN") == 0);
    assert(trace.integers[0] == INT64_C(0x123456789ABCDEF) && trace.number == .75);
    assert(strcmp(trace.text, "copied string") == 0 && trace.blob[0] == 0 && trace.blob[3] == 255);
    assert(trace.midi[1] == 144 && trace.midi[2] == 60 && trace.character == 'Z');
    asig_osc_message message;
    assert(asig_osc_message_init(&message) == ASIG_OK);
    assert(asig_osc_message_set(&message, values, 10) == ASIG_OK);
    values[6].value.character = 256;
    assert(asig_osc_message_set(&message, values, 10) == ASIG_INVALID_ARGUMENT);
    assert(strcmp(asig_osc_message_get_types(&message), "hfdsbmcTFN") == 0);
    asig_osc_message_destroy(&message);
    asig_osc_message_destroy(&message);
    asig_osc_data_send_destroy(&sender);
    asig_osc_data_receive_destroy(&receiver);
}

static void test_allocations_and_rollback(void)
{
    asig_sample data[64] = {0};
    asig_stream input;
    asig_stream_init(&input, 64, data, NULL, NULL);
    for (int failure = 0; failure < 5; failure++)
    {
        allocation_state state = {failure, 0, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_osc_send sender;
        asig_status status = asig_osc_send_init(&sender, 48000, 64, &input, "127.0.0.1", 12345, "/a", &allocator);
        assert(status == (failure < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_osc_send_destroy(&sender);
        assert(state.live == 0);
        state.remaining = failure;
        asig_osc_data_send typed;
        status = asig_osc_data_send_init(&typed, 48000, 64, "i", "127.0.0.1", 12345, "/a", &allocator);
        assert(status == (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        if (status == ASIG_OK)
        {
            asig_osc_value value = {ASIG_OSC_INT32, {0}};
            state.remaining = 0;
            assert(asig_osc_data_send_enqueue_values(&typed, &value, 1) == ASIG_OUT_OF_MEMORY);
            assert(typed.pending_count == 0);
        }

        asig_osc_data_send_destroy(&typed);
        assert(state.live == 0);
        state.remaining = failure;
        asig_osc_data_receive receiver;
        message_trace trace = {0};
        const char *patterns[] = {"/a", "/b"};
        status = asig_osc_data_receive_init(&receiver, 48000, 64, 0, patterns, 2,
                                           typed_callback, NULL, &trace, &allocator);
        assert(status == (failure < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        if (status == ASIG_OK)
        {
            state.remaining = 0;
            const char *replacement[] = {"/replacement"};
            assert(asig_osc_data_receive_set_patterns(&receiver, replacement, 1) == ASIG_OUT_OF_MEMORY);
            assert(receiver.pattern_count == 2 && strcmp(receiver.patterns[0], "/a") == 0);
        }

        asig_osc_data_receive_destroy(&receiver);
        assert(state.live == 0);
    }

    asig_osc_list_receiver producer;
    allocation_state state = {-1, 0, 0};
    asig_allocator allocator = {&state, allocate, resize, release};
    assert(asig_osc_list_receiver_init(&producer, 48000, 64, 0, 3, &allocator) == ASIG_OK);
    state.remaining = 0;
    assert(asig_osc_list_receiver_add_address(&producer, "/a") == ASIG_OUT_OF_MEMORY);
    assert(producer.addresses == NULL);
    state.remaining = -1;
    assert(asig_osc_list_receiver_add_address(&producer, "/a") == ASIG_OK);
    for (int failure = 0; failure < 3; failure++)
    {
        allocation_state view_state = {failure, 0, 0};
        asig_allocator view_allocator = {&view_state, allocate, resize, release};
        asig_osc_list_receive view;
        asig_status status = asig_osc_list_receive_init(&view, 48000, 64, &producer, "/a", 2, &view_allocator);
        assert(status == (failure < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_osc_list_receive_destroy(&view);
        assert(view_state.live == 0);
    }

    asig_osc_list_receive view;
    assert(asig_osc_list_receive_init(&view, 48000, 64, &producer, "/a", 3, NULL) == ASIG_INVALID_ARGUMENT);
    asig_osc_list_receive_destroy(&view);
    asig_osc_list_receiver_destroy(&producer);
    assert(state.live == 0);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "osc_send") == 0)
        {
            test_scalar_sender();

            return 0;
        }

        if (strcmp(argv[1], "osc_list_receiver") == 0)
        {
            test_list_wire_filter();

            return 0;
        }

        if (strcmp(argv[1], "osc_list_receive") == 0)
        {
            test_list_wire_filter();

            return 0;
        }

        if (strcmp(argv[1], "osc_data_receive") == 0)
        {
            test_typed_queue_and_lifetimes();

            return 0;
        }

        if (strcmp(argv[1], "osc_data_send") == 0)
        {
            test_message_and_full_width_payloads();

            return 0;
        }

        if (strcmp(argv[1], "osc_message") == 0)
        {
            test_message_and_full_width_payloads();

            return 0;
        }

        return 1;
    }

    test_scalar_sender();
    test_list_reference(8000, 1);
    test_list_reference(44100, 7);
    test_list_reference(48000, 64);
    test_list_wire_filter();
    test_typed_queue_and_lifetimes();
    test_message_and_full_width_payloads();
    test_allocations_and_rollback();

    return 0;
}
