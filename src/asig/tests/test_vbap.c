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

#include "vbap.h"
#include "binaural_panner.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Allocator counters support transactional failure and render-allocation checks. */
typedef struct
{
    int calls;
    int fail_at;
    int live;
} allocation_state;

/* Fail one chosen allocation, retaining ownership accounting. */
static void * tracked_alloc(void *context, size_t bytes)
{
    allocation_state * state = context;
    state->calls++;
    if (state->calls == state->fail_at)
    {
        return NULL;
    }

    void *result = malloc(bytes);
    state->live += result != NULL;

    return result;
}

/* Reallocation is unused by these utility processors. */
static void * tracked_realloc(void *context, void *pointer, size_t bytes)
{
    allocation_state * state = context;
    state->calls++;
    if (state->calls == state->fail_at)
    {
        return NULL;
    }

    void *result = realloc(pointer, bytes);
    if (!pointer && result)
    {
        state->live++;
    }

    return result;
}

/* Release a tracked allocation. */
static void tracked_free(void *context, void *pointer)
{
    allocation_state * state = context;
    if (pointer)
    {
        state->live--;
    }

    free(pointer);
}

/* Compare all four general panning variants against independently retained original kernels. */

/* Geometry preparation, explicit triplets, remapping and ownership are independent of gain rendering. */
static void test_geometry(void)
{
    const float azimuth[] = {45, 135, 225, 315};
    const float elevation[] = {35.2643897f, -35.2643897f, 35.2643897f, -35.2643897f};
    asig_vbap self, copy;
    assert(asig_vbap_init(&self, 3, 4, azimuth, elevation, NULL, 0, NULL) == ASIG_OK);
    assert(self.ls_set_am == 4);
    asig_vbap_compute_spans(&self, 45, 35.2643897f, 0, 0);
    assert(fabs(self.gains[0] - 1) < 1e-5);
    int triplets[4][3], zero_based[4][3];
    assert(asig_vbap_get_triplets(&self, triplets, 3) == ASIG_INVALID_ARGUMENT);
    assert(asig_vbap_get_triplets(&self, triplets, 4) == ASIG_OK);
    for (int i = 0; i < 4; i++)
    {
        for (int j = 0; j < 3; j++)
        {
            zero_based[i][j] = triplets[i][j] - 1;
        }
    }

    assert(asig_vbap_init(&copy, 3, 4, azimuth, elevation, (const int (*)[3])zero_based, 4, NULL) == ASIG_OK);
    for (int i = 0; i < 4; i++)
    {
        for (int j = 0; j < 9; j++)
        {
            assert(copy.ls_sets[i].inv_mx[j] == self.ls_sets[i].inv_mx[j]);
        }
    }

    asig_vbap_destroy(&copy);
    const int patches[] = {2, 4, 6, 8};
    assert(asig_vbap_map_outputs(&self, patches, 12) == ASIG_OK);
    assert(asig_vbap_map_outputs(&self, patches, 12) == ASIG_INVALID_ARGUMENT);
    asig_vbap_compute_spans(&self, 0, 0, .4, .2);
    assert(asig_vbap_clone(&copy, &self, NULL) == ASIG_OK);
    asig_vbap_destroy(&self);
    asig_vbap_compute_spans(&copy, 30, 20, .4, .2);
    for (int i = 0; i < 12; i += 2)
    {
        assert(copy.gains[i] == 0);
    }

    asig_vbap_destroy(&copy);
    const int invalid[][3] = {{0, 1, 100}};
    assert(asig_vbap_init(&self, 3, 4, azimuth, elevation, invalid, 1, NULL) == ASIG_INVALID_ARGUMENT);
    asig_vbap_destroy(&self);
    assert(asig_vbap_init(&self, 3, 0, azimuth, elevation, NULL, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_vbap_destroy(&self);
    assert(asig_vbap_init_from_file(&self, "/nonexistent/asig_vbap.txt", NULL) == ASIG_IO_ERROR);
    asig_vbap_destroy(&self);
    FILE *file = fopen("test_vbap_layout.txt", "w");
    assert(file);
    fprintf(file, "4\n45 35.2643897\n135 -35.2643897\n225 35.2643897\n315 -35.2643897\n");
    fclose(file);
    assert(asig_vbap_init_from_file(&self, "test_vbap_layout.txt", NULL) == ASIG_OK);
    asig_vbap_destroy(&self);
    file = fopen("test_vbap_layout.txt", "w");
    assert(file);
    fprintf(file, "6\n0 0\n");
    fclose(file);
    assert(asig_vbap_init_from_file(&self, "test_vbap_layout.txt", NULL) == ASIG_MALFORMED_FILE);
    asig_vbap_destroy(&self);
    assert(remove("test_vbap_layout.txt") == 0);
}

/* Every builder/allocation failure frees partial geometry; rendering consumes no allocator calls. */
static void test_allocator(void)
{
    allocation_state state = {0, 0, 0};
    asig_allocator allocator = {&state, tracked_alloc, tracked_realloc, tracked_free};
    const float azimuth[] = {-180, -150, -120, -90, -60, -30, 0, 30, 60, 90, 120, 150};
    asig_vbap self, copy;
    assert(asig_vbap_init(&self, 2, 12, azimuth, NULL, NULL, 0, &allocator) == ASIG_OK);
    assert(self.owned_sets && self.ls_set_am == 12);
    int allocations = state.calls;
    asig_vbap_compute_spans(&self, 30, 0, .5, 0);
    asig_vbap_compute_spans_flipped(&self, 30, 0, .5, 0);
    assert(state.calls == allocations);
    state.fail_at = state.calls + 1;
    assert(asig_vbap_clone(&copy, &self, &allocator) == ASIG_OUT_OF_MEMORY);
    asig_vbap_destroy(&copy);
    state.fail_at = 0;
    asig_vbap_destroy(&self);
    assert(state.live == 0);
    for (int fail = 1; fail <= allocations; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_vbap_init(&self, 2, 12, azimuth, NULL, NULL, 0, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_vbap_destroy(&self);
        assert(state.live == 0);
    }

    state.fail_at = 0;
    const float spatial_azimuth[] = {45, 135, 225, 315};
    const float elevation[] = {35.2643897f, -35.2643897f, 35.2643897f, -35.2643897f};
    int before = state.calls;
    assert(asig_vbap_init(&self, 3, 4, spatial_azimuth, elevation, NULL, 0, &allocator) == ASIG_OK);
    allocations = state.calls - before;
    asig_vbap_destroy(&self);
    assert(state.live == 0);
    for (int fail = 1; fail <= allocations; fail++)
    {
        state.fail_at = state.calls + fail;
        assert(asig_vbap_init(&self, 3, 4, spatial_azimuth, elevation, NULL, 0, &allocator) == ASIG_OUT_OF_MEMORY);
        asig_vbap_destroy(&self);
        assert(state.live == 0);
    }
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "vbap") == 0)
        {
            test_geometry();

            return 0;
        }

        return 1;
    }

    test_geometry();
    test_allocator();

    return 0;
}
