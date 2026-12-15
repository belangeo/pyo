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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void equal_samples(const asig_sample * actual, const asig_sample * expected, size_t count)
{
    for (size_t i = 0; i < count; i++)
    {
        assert(fabs(actual[i] - expected[i]) < 1e-6);
    }
}

/* Inject allocation failures and count live ownership. */
typedef struct
{
    int remaining;
    int live;
} allocation_state;

static void * allocate(void * context, size_t size)
{
    allocation_state * state = context;
    if (!state->remaining--)
    {
        return NULL;
    }

    void * result = malloc(size);
    if (result)
    {
        state->live++;
    }

    return result;
}

static void * reallocate(void * context, void * pointer, size_t size)
{
    allocation_state * state = context;
    if (!state->remaining--)
    {
        return NULL;
    }

    void * result = realloc(pointer, size);
    if (result && !pointer)
    {
        state->live++;
    }

    return result;
}

static void release(void * context, void * pointer)
{
    allocation_state * state = context;
    if (pointer)
    {
        state->live--;
        free(pointer);
    }
}

/* Check reciprocal-peak smoothing independently of the generation fixture. */
static void test_chebyshev_normalization(void)
{
    asig_cheby_table table;
    const asig_sample amplitude[] = {1};
    assert(asig_cheby_table_init(&table, 32, 8000, NULL) == ASIG_OK);
    assert(asig_cheby_table_generate(&table, amplitude, 1) == ASIG_OK);
    asig_sample curve[16];
    assert(asig_cheby_table_normalization(&table, 1, curve, 16) == ASIG_OK);
    asig_sample last = 16;
    assert(curve[0] == last);
    for (int i = 1; i < 16; i++)
    {
        asig_sample value = 16. / i;
        last = value + (last - value) * .95;
        assert(curve[i] == last);
    }

    const asig_sample boosted[] = {2};
    assert(asig_cheby_table_generate(&table, boosted, 1) == ASIG_OK);
    asig_sample guard = table.storage.table.data[32];
    assert(asig_cheby_table_normalization(&table, 0, curve, 16) == ASIG_OK);
    assert(table.storage.table.data[31] == 1 && table.storage.table.data[32] == guard);
    assert(asig_cheby_table_normalization(&table, 0, curve, 15) == ASIG_INVALID_ARGUMENT);
    asig_cheby_table_destroy(&table);
}

static void test_recorders(void)
{
    asig_sample samples[8] = {.1, .2, .2, .3, .4, .5, .6, .7};
    asig_sample triggers[8] = {0, 0, 1, 0, 0, 0, 0, 0};
    asig_stream input = {0}, trigger = {0};
    input.data = samples;
    input.bufsize = 8;
    trigger.data = triggers;
    trigger.bufsize = 8;
    asig_new_table table;
    assert(asig_new_table_init(&table, 5. / 8000, 8000, .25, NULL) == ASIG_OK);
    asig_table_rec recorder;
    assert(asig_table_rec_init(&recorder, 8000, 8, &table.storage.table, &input, 0, NULL) == ASIG_OK);
    asig_table_rec_reset(&recorder);
    asig_table_rec_process(&recorder);
    equal_samples(table.storage.table.data, samples, 5);
    assert(recorder.triggers[4] == 1 && recorder.pointer == 5 && !recorder.active);
    for (int i = 0; i < 8; i++)
    {
        assert(recorder.time[i] == (i < 5 ? i : 5));
    }

    asig_table_rec_time_stream time;
    assert(asig_table_rec_time_stream_init(&time, 8000, 8, &recorder, NULL) == ASIG_OK);
    asig_object_set_mul(&time.base, 2);
    asig_table_rec_time_stream_process(&time);
    for (int i = 0; i < 8; i++)
    {
        assert(time.base.data[i] == recorder.time[i] * 2);
    }

    assert(asig_new_table_set_size(&table, 2) == ASIG_OK);
    asig_table_rec_process(&recorder);
    assert(recorder.pointer == 2);
    asig_table_rec_time_stream_destroy(&time);
    asig_table_rec_destroy(&recorder);

    assert(asig_new_table_set_size(&table, 5) == ASIG_OK);
    asig_table_reset(&table.storage.table);
    asig_trig_table_rec triggered;
    assert(asig_trig_table_rec_init(&triggered, 8000, 8, &table.storage.table, &input, &trigger, 0, NULL) == ASIG_OK);
    asig_trig_table_rec_process(&triggered);
    equal_samples(table.storage.table.data, samples + 2, 5);
    assert(triggered.triggers[4] == 1 && triggered.pointer == 5);
    asig_trig_table_rec_time_stream triggered_time;
    assert(asig_trig_table_rec_time_stream_init(&triggered_time, 8000, 8, &triggered, NULL) == ASIG_OK);
    asig_trig_table_rec_time_stream_process(&triggered_time);
    equal_samples(triggered_time.base.data, triggered.time, 8);
    asig_trig_table_rec_time_stream_destroy(&triggered_time);
    asig_trig_table_rec_destroy(&triggered);

    assert(asig_new_table_set_size(&table, 16) == ASIG_OK);
    assert(asig_trig_table_rec_init(
        &triggered,
        8000,
        8,
        &table.storage.table,
        &input,
        &trigger,
        .0004,
        NULL
    ) == ASIG_OK);
    assert(triggered.fade_samples == 4);
    asig_trig_table_rec_destroy(&triggered);
    assert(asig_new_table_set_size(&table, 5) == ASIG_OK);

    asig_table_reset(&table.storage.table);
    asig_table_put put;
    assert(asig_table_put_init(&put, 8000, 8, &table.storage.table, &input, NULL) == ASIG_OK);
    asig_table_put_process(&put);
    assert(put.pointer == 5 && !put.active && put.triggers[5] == 1);
    assert(table.storage.table.data[0] == samples[0]);
    assert(table.storage.table.data[2] == samples[3]);
    asig_table_put_destroy(&put);
    asig_new_table_destroy(&table);
}

static void test_morph(void)
{
    asig_data_table destination, first, second;
    assert(asig_data_table_init(&destination, 8, 8000, NULL) == ASIG_OK);
    assert(asig_data_table_init(&first, 8, 8000, NULL) == ASIG_OK);
    assert(asig_data_table_init(&second, 8, 8000, NULL) == ASIG_OK);
    for (size_t i = 0; i < 8; i++)
    {
        first.table.data[i] = i;
        second.table.data[i] = -(asig_sample)i * .5;
    }

    asig_sample samples[8] = {.25};
    asig_stream input = {0};
    input.data = samples;
    input.bufsize = 8;
    const asig_table * sources[] = {&first.table, &second.table};
    asig_table_morph morph;
    assert(asig_table_morph_init(&morph, 8000, 8, &destination.table, &input, sources, 2, NULL) == ASIG_OK);
    asig_table_morph_process(&morph);
    for (size_t i = 0; i < 8; i++)
    {
        assert(destination.table.data[i] == first.table.data[i] * .75 + second.table.data[i] * .25);
    }

    assert(asig_data_table_resize(&destination, 17) == ASIG_OK);
    asig_table_morph_process(&morph);
    samples[0] = NAN;
    asig_table_morph_process(&morph);
    asig_table_morph_destroy(&morph);
    asig_data_table_destroy(&destination);
    asig_data_table_destroy(&first);
    asig_data_table_destroy(&second);
}

/* Shrinking preserves the existing sample at the new guard position. */
static void test_new_table_resize_guard(void)
{
    asig_new_table table;
    assert(asig_new_table_init(&table, .001, 8000, 0, NULL) == ASIG_OK);
    for (size_t i = 0; i <= 8; i++)
    {
        table.storage.table.data[i] = (asig_sample)i;
    }

    assert(asig_new_table_set_size(&table, 5) == ASIG_OK);
    assert(table.storage.table.data[5] == 5);
    assert(asig_new_table_set_length(&table, 4. / 8000) == ASIG_OK);
    assert(table.storage.table.data[4] == 4);
    asig_new_table_destroy(&table);
}

static void test_pad_and_failures(void)
{
    for (int remaining = 0; remaining < 5; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, reallocate, release};
        asig_pad_synth_table pad;
        asig_status status = asig_pad_synth_table_init(&pad, 128, 8000, &allocator);
        if (status == ASIG_OK)
        {
            srand(17);
            assert(asig_pad_synth_table_generate(&pad) == ASIG_OK);
            assert(pad.storage.table.data[128] == pad.storage.table.data[0]);
            for (size_t i = 0; i < 128; i++)
            {
                assert(isfinite(pad.storage.table.data[i]));
                assert(fabs(pad.storage.table.data[i]) <= .708);
            }

            asig_sample * data = pad.storage.table.data;
            state.remaining = 0;
            assert(asig_pad_synth_table_set_size(&pad, 256) == ASIG_OUT_OF_MEMORY);
            assert(pad.storage.table.data == data && pad.storage.table.size == 128);
        }

        asig_pad_synth_table_destroy(&pad);
        asig_pad_synth_table_destroy(&pad);
        assert(state.live == 0);
    }

    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, reallocate, release};
        asig_sample samples[8] = {0};
        asig_stream input = {0};
        input.data = samples;
        input.bufsize = 8;
        asig_new_table table;
        assert(asig_new_table_init(&table, .01, 8000, 0, NULL) == ASIG_OK);
        asig_table_rec recorder;
        asig_table_rec_init(&recorder, 8000, 8, &table.storage.table, &input, 0, &allocator);
        asig_table_rec_destroy(&recorder);
        asig_table_rec_destroy(&recorder);
        assert(state.live == 0);
        asig_new_table_destroy(&table);
    }
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "new_table") == 0)
        {
            test_new_table_resize_guard();

            return 0;
        }

        return 1;
    }

    test_chebyshev_normalization();
    test_recorders();
    test_morph();
    test_pad_and_failures();
    test_new_table_resize_guard();
    puts("remaining table DSP tests passed");

    return 0;
}
