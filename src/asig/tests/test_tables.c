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

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Allocation counter used to fail each owned allocation deterministically. */
typedef struct
{
    int remaining;
    int live;
} allocation_state;

static void *test_alloc(void *context, size_t bytes)
{
    allocation_state *state = context;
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

static void *test_realloc(void *context, void *data, size_t bytes)
{
    allocation_state *state = context;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    return realloc(data, bytes);
}

static void test_free(void *context, void *data)
{
    allocation_state *state = context;
    if (data)
    {
        state->live--;
        free(data);
    }
}

static void test_validation_helpers(void)
{
    allocation_state state = {10, 0};
    asig_allocator allocator = {&state, test_alloc, test_realloc, test_free};
    asig_allocator defaults = asig_default_allocator();
    assert(asig_allocator_is_valid(&defaults));
    assert(asig_allocator_is_valid(&allocator));
    assert(!asig_allocator_is_valid(NULL));

    for (int missing = 0; missing < 3; missing++)
    {
        asig_allocator invalid = allocator;
        if (missing == 0)
        {
            invalid.alloc = NULL;
        }
        else if (missing == 1)
        {
            invalid.realloc = NULL;
        }
        else
        {
            invalid.free = NULL;
        }

        assert(!asig_allocator_is_valid(&invalid));
        asig_data_table table;
        assert(asig_data_table_init(&table, 4, 48000, &invalid) == ASIG_INVALID_ARGUMENT);
        asig_data_table_destroy(&table);
    }

    size_t limit = SIZE_MAX / sizeof(asig_sample) - 1;
    if (limit > PTRDIFF_MAX)
    {
        limit = PTRDIFF_MAX;
    }

    assert(!asig_table_size_is_valid(0));
    assert(asig_table_size_is_valid(1));
    assert(asig_table_size_is_valid(limit));
    assert(!asig_table_size_is_valid(limit + 1));
    assert(!asig_table_size_is_valid(SIZE_MAX));

    asig_data_table table;
    assert(asig_data_table_init(&table, limit + 1, 48000, &allocator) == ASIG_INVALID_ARGUMENT);
    asig_data_table_destroy(&table);
    assert(state.remaining == 10 && state.live == 0);

    table.allocator = allocator;
    assert(asig_data_table_init(&table, 4, 48000, &table.allocator) == ASIG_OK);
    asig_sample *data = table.table.data;
    assert(asig_data_table_resize(&table, limit + 1) == ASIG_INVALID_ARGUMENT);
    assert(table.table.data == data && table.table.size == 4);
    asig_data_table_destroy(&table);
    assert(state.remaining == 9 && state.live == 0);
}

static void test_allocation_failures(void)
{
    allocation_state state = {0, 0};
    asig_allocator allocator = {&state, test_alloc, test_realloc, test_free};
    asig_data_table table;
    assert(asig_data_table_init(&table, 16, 48000, &allocator) == ASIG_OUT_OF_MEMORY);
    asig_data_table_destroy(&table);
    assert(state.live == 0);
    state.remaining = 10;
    assert(asig_data_table_init(&table, 16, 48000, &allocator) == ASIG_OK);
    asig_sample *data = table.table.data;
    state.remaining = 0;
    assert(asig_data_table_resize(&table, 32) == ASIG_OUT_OF_MEMORY);
    assert(table.table.data == data && table.table.size == 16);
    for (int failure = 0; failure < 2; failure++)
    {
        state.remaining = failure;
        asig_table_read reader;
        assert(asig_table_read_init(&reader, 48000, 16, &table.table, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_table_read_destroy(&reader);
        assert(state.live == 1);
    }

    state.remaining = 10;
    table.table.data[0] = .25;
    assert(asig_data_table_resize(&table, 32) == ASIG_OK);
    assert(table.table.data[0] == .25 && table.table.data[31] == 0 && table.table.data[32] == .25);
    asig_data_table_destroy(&table);
    assert(state.live == 0);
    assert(asig_data_table_init(&table, 0, 48000, NULL) == ASIG_INVALID_ARGUMENT);
    asig_data_table_destroy(&table);
}

static void test_shared_table_order(void)
{
    asig_server server;
    asig_server_init(&server, NULL);
    assert(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    asig_data_table table;
    assert(asig_data_table_init_from_server(&table, 8, &server, NULL) == ASIG_OK);
    asig_sample input[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    asig_sample positions[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    asig_stream signal, position;
    asig_stream_init(&signal, 8, input, NULL, NULL);
    asig_stream_init(&position, 8, positions, NULL, NULL);
    asig_table_write writer;
    asig_table_read reader;
    assert(asig_table_write_init_from_server(&writer, &server, &table.table, &signal, &position, NULL) == ASIG_OK);
    assert(asig_table_read_init_from_server(&reader, &server, &table.table, NULL) == ASIG_OK);
    writer.mode = 1;
    asig_table_read_set_freq(&reader, 6000);
    asig_table_read_set_loop(&reader, 1);
    assert(asig_server_add(&server, &writer.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &reader.base.stream) == ASIG_OK);
    asig_table_write_play(&writer);
    asig_table_read_play(&reader);
    float output[8];
    asig_server_process(&server, output, NULL, NULL);
    for (int i = 0; i < 8; i++)
    {
        assert(reader.base.data[i] == input[i]);
    }

    asig_table_read_destroy(&reader);
    asig_table_write_destroy(&writer);
    asig_data_table_destroy(&table);
    asig_server_destroy(&server);
}

static void test_boundaries(void)
{
    asig_data_table large, small;
    assert(asig_data_table_init(&large, 16, 48000, NULL) == ASIG_OK);
    assert(asig_data_table_init(&small, 1, 48000, NULL) == ASIG_OK);
    asig_sample values[16];
    for (int i = 0; i < 16; i++)
    {
        values[i] = i;
    }

    asig_table_set(&large.table, values);
    small.table.data[0] = small.table.data[1] = .25;
    asig_table_read reader;
    assert(asig_table_read_init(&reader, 48000, 8, &large.table, NULL) == ASIG_OK);
    asig_table_read_set_loop(&reader, 1);
    asig_table_read_set_freq(&reader, 48000 * 3.125);
    asig_table_read_play(&reader);
    asig_table_read_process(&reader);
    for (int i = 0; i < 8; i++)
    {
        assert(reader.base.data[i] == i * 2);
        assert(reader.triggers[i] == (i > 0));
    }

    asig_table_read_set_freq(&reader, -48000 * 3.125);
    asig_table_read_play(&reader);
    asig_table_read_process(&reader);
    assert(reader.base.data[1] == 14);
    assert(reader.triggers[1] == 0);
    assert(reader.triggers[2] == 1);
    assert(asig_table_read_set_table(&reader, &small.table) == ASIG_OK);
    assert(asig_table_read_set_interp(&reader, 4) == ASIG_OK);
    asig_table_read_process(&reader);
    for (int i = 0; i < 8; i++)
    {
        assert(reader.base.data[i] == .25);
    }

    asig_table_read_set_freq(&reader, NAN);
    asig_table_read_process(&reader);
    assert(reader.base.data[0] == .25);
    asig_table_read_set_keep_last(&reader, 1);
    asig_table_read_stop(&reader);
    assert(reader.base.data[0] == .25 && !reader.base.stream.active);
    assert(asig_table_read_set_interp(&reader, 5) == ASIG_INVALID_ARGUMENT);
    assert(asig_table_read_set_table(&reader, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_read_destroy(&reader);

    asig_sample signal[8] = {.5, .5, .5, .5, .5, .5, .5, .5};
    asig_sample positions[8] = {15, 15, 15, 15, 15, 15, 15, 15};
    asig_stream input, pos;
    asig_stream_init(&input, 8, signal, NULL, NULL);
    asig_stream_init(&pos, 8, positions, NULL, NULL);
    asig_table_write writer;
    assert(asig_table_write_init(&writer, 48000, 8, &large.table, &input, &pos, NULL) == ASIG_OK);
    asig_table_write_set_mode(&writer, 1);
    asig_table_write_process(&writer);
    assert(writer.last_pos == 15);
    assert(asig_table_write_set_table(&writer, &small.table) == ASIG_OK);
    assert(writer.last_pos == -1);
    positions[0] = 0;
    positions[1] = NAN;
    positions[2] = INFINITY;
    positions[3] = -INFINITY;
    positions[4] = 1e30;
    positions[5] = -1e30;
    positions[6] = 1;
    positions[7] = -2;
    asig_table_write_process(&writer);
    assert(small.table.data[0] == .5 && writer.count == 1);
    input.bufsize = 7;
    assert(asig_table_write_set_input(&writer, &input) == ASIG_INVALID_ARGUMENT);
    assert(asig_table_write_set_pos(&writer, &input) == ASIG_INVALID_ARGUMENT);
    assert(writer.input == &input && writer.pos == &pos);
    input.bufsize = 8;
    assert(asig_table_write_set_pos(&writer, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_table_write_set_input(&writer, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_table_write_set_table(&writer, NULL) == ASIG_INVALID_ARGUMENT);
    asig_table_write_destroy(&writer);
    asig_data_table_destroy(&small);
    asig_data_table_destroy(&large);
}

static void test_copy_destination_bounds(void)
{
    asig_sample source_data[5] = {1, 2, 3, 4, 1};
    asig_sample destination_data[5] = {0, 0, 0, 0, 9};
    asig_table source, destination;
    asig_table_init(&source, source_data, 4, 48000);
    asig_table_init(&destination, destination_data, 4, 48000);

    size_t invalid_ranges[][2] = {{3, 2}, {4, 1}, {5, 0}, {SIZE_MAX, 2}, {1, SIZE_MAX}};
    for (size_t i = 0; i < sizeof(invalid_ranges) / sizeof(invalid_ranges[0]); i++)
    {
        asig_table_copy(&destination, &source, 0, invalid_ranges[i][0], invalid_ranges[i][1]);
        for (size_t j = 0; j < destination.size; j++)
        {
            assert(destination_data[j] == 0);
        }

        assert(destination_data[4] == 9);
    }

    asig_table_copy(&destination, &source, 0, 4, 0);
    asig_table_copy(&destination, &source, 1, 1, 3);
    assert(destination_data[0] == 0 && destination_data[1] == 2);
    assert(destination_data[2] == 3 && destination_data[3] == 4 && destination_data[4] == 9);

    asig_table_copy(&destination, &source, 0, 0, 4);
    assert(memcmp(destination_data, source_data, 4 * sizeof(*source_data)) == 0);
    assert(destination_data[4] == 9);

    asig_table_copy(&destination, &destination, 0, 1, 3);
    for (size_t i = 0; i < destination.size; i++)
    {
        assert(destination_data[i] == 1);
    }

    assert(destination_data[4] == 9);
}

static void test_unsigned_sizes_and_signed_offsets(void)
{
    asig_data_table table;
    assert(asig_data_table_init(&table, SIZE_MAX, 48000, NULL) == ASIG_INVALID_ARGUMENT);
    asig_data_table_destroy(&table);
    assert(asig_data_table_init(&table, 5, 48000, NULL) == ASIG_OK);
    asig_sample values[5] = {0, 1, 2, 3, 4};
    ptrdiff_t rotations[] = {-7, -5, -2, 0, 2, 5, 7, PTRDIFF_MIN};
    for (size_t r = 0; r < sizeof(rotations) / sizeof(rotations[0]); r++)
    {
        asig_table_set(&table.table, values);
        asig_table_rotate(&table.table, rotations[r]);
        ptrdiff_t offset = rotations[r] % 5;
        if (offset < 0)
        {
            offset += 5;
        }

        for (size_t i = 0; i < 5; i++)
        {
            assert(table.table.data[i] == values[(i + (size_t)offset) % 5]);
        }
    }

    asig_sample *allocation = table.table.data;
    assert(asig_data_table_resize(&table, SIZE_MAX) == ASIG_INVALID_ARGUMENT);
    assert(table.table.data == allocation && table.table.size == 5);
    asig_sample recorded[7] = {10, 11, 12, 13, 14, 15, 16};
    table.table.pointer = 4;
    asig_table_record_chunk(&table.table, recorded, 7);
    assert(table.table.pointer == 1 && table.table.data[0] == 16);
    asig_data_table_destroy(&table);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "data_table") == 0)
        {
            test_boundaries();

            return 0;
        }

        return 1;
    }

    test_validation_helpers();
    test_copy_destination_bounds();
    test_unsigned_sizes_and_signed_offsets();
    test_boundaries();
    test_allocation_failures();

    test_shared_table_order();
    return 0;
}
