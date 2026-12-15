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

#include "attack_detector.h"

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Failing allocator tracks ownership on both allocation failure paths. */
typedef struct
{
    int remaining, live;
} attack_allocations;

static void *attack_allocate(void *context, size_t bytes)
{
    attack_allocations *state = context;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *data = malloc(bytes);
    state->live += data != NULL;

    return data;
}

static void *attack_resize(void *context, void *data, size_t bytes)
{
    if (!data)
    {
        return attack_allocate(context, bytes);
    }

    return realloc(data, bytes);
}

static void attack_free(void *context, void *data)
{
    attack_allocations *state = context;
    if (data)
    {
        state->live--;
        free(data);
    }
}

static void limits_and_failures(void)
{
    asig_sample input[8] = {0};
    asig_stream stream;
    asig_stream_init(&stream, 8, input, NULL, NULL);
    asig_attack_detector detector;
    for (int fail = 0; fail < 2; fail++)
    {
        attack_allocations state = {fail, 0};
        asig_allocator allocator = {&state, attack_allocate, attack_resize, attack_free};
        assert(asig_attack_detector_init(&detector, 48000, 8, &stream, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_attack_detector_destroy(&detector);
        assert(state.live == 0);
    }

    assert(asig_attack_detector_init(&detector, NAN, 8, &stream, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_init(&detector, 1e100, 8, &stream, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_init(&detector, 1, 8, &stream, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_init(&detector, 48000, 9, &stream, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_init(&detector, 48000, 8, &stream, NULL) == ASIG_OK);
    assert(asig_attack_detector_set_deltime(&detector, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_set_cutoff(&detector, INFINITY) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_set_maxthresh(&detector, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_set_minthresh(&detector, NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_set_reltime(&detector, 1e30) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_set_deltime(&detector, -1) == ASIG_OK);
    assert(detector.deltime == (asig_sample)0.001);
    assert(asig_attack_detector_set_deltime(&detector, 1) == ASIG_OK);
    assert(detector.deltime == (asig_sample)0.05);
    assert(asig_attack_detector_set_cutoff(&detector, -1) == ASIG_OK && detector.cutoff == 1);
    assert(asig_attack_detector_set_cutoff(&detector, 2000) == ASIG_OK && detector.cutoff == 1000);
    assert(asig_attack_detector_set_maxthresh(&detector, 20) == ASIG_OK && detector.maxthresh == 18);
    assert(asig_attack_detector_set_maxthresh(&detector, -1) == ASIG_OK && detector.maxthresh == 0);
    assert(asig_attack_detector_set_minthresh(&detector, -100) == ASIG_OK && detector.minthresh == -90);
    assert(asig_attack_detector_set_minthresh(&detector, 1) == ASIG_OK && detector.minthresh == 0);
    assert(asig_attack_detector_set_reltime(&detector, -1) == ASIG_OK);
    assert(detector.reltime == (asig_sample)0.001);
    assert(asig_attack_detector_set_input(&detector, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_attack_detector_set_input(&detector, &detector.base.stream) == ASIG_INVALID_ARGUMENT);
    assert(detector.input == &stream);
    detector.timer = LONG_MAX;
    asig_attack_detector_process(&detector);
    assert(detector.timer == LONG_MAX);
    asig_object_set_mul(&detector.base, 2);
    asig_object_set_add(&detector.base, 3);
    asig_attack_detector_process(&detector);
    for (int i = 0; i < 8; i++)
    {
        assert(detector.base.data[i] == 3);
    }

    asig_object_play(&detector.base);
    assert(detector.base.stream.active);
    asig_object_stop(&detector.base);
    assert(!detector.base.stream.active && detector.base.data[0] == 0);
    asig_attack_detector_destroy(&detector);
}

int main(void)
{

    limits_and_failures();
    puts("AttackDetector native tests passed.");

    return 0;
}
