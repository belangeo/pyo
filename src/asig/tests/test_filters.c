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
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Injectable allocation failures with live-block accounting. */
typedef struct
{
    int remaining;
    int live;
} allocation_state;

static void *allocate(void *context, size_t bytes)
{
    allocation_state *state = context;
    if (state->remaining-- == 0)
    {
        return NULL;
    }

    void *memory = malloc(bytes);
    if (memory)
    {
        state->live++;
    }

    return memory;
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

static void *resize(void *context, void *memory, size_t bytes)
{
    (void)context;

    return realloc(memory, bytes);
}

static void test_biquad_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_biquad self;
        asig_status status = asig_biquad_init(&self, 8000, 17, &source, kind, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_biquad_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_biquadx_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_biquadx self;
        asig_status status = asig_biquadx_init(&self, 8000, 17, &source, kind, 3, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            asig_sample *previous = self.storage;
            int dimension = self.stages;
            assert(asig_biquadx_set_stages(&self, 0) == ASIG_INVALID_ARGUMENT);
            state.remaining = 0;
            assert(asig_biquadx_set_stages(&self, 5) == ASIG_OUT_OF_MEMORY);
            assert(self.storage == previous && self.stages == dimension);
            state.remaining = 100;
            assert(asig_biquadx_set_stages(&self, 5) == ASIG_OK);
        }

        asig_biquadx_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_biquada_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    asig_stream coefficient_b0;
    asig_stream_init(&coefficient_b0, 17, samples, NULL, NULL);
    asig_stream coefficient_b1;
    asig_stream_init(&coefficient_b1, 17, samples, NULL, NULL);
    asig_stream coefficient_b2;
    asig_stream_init(&coefficient_b2, 17, samples, NULL, NULL);
    asig_stream coefficient_a0;
    asig_stream_init(&coefficient_a0, 17, samples, NULL, NULL);
    asig_stream coefficient_a1;
    asig_stream_init(&coefficient_a1, 17, samples, NULL, NULL);
    asig_stream coefficient_a2;
    asig_stream_init(&coefficient_a2, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_biquada self;
        asig_status status = asig_biquada_init(&self, 8000, 17, &source, &coefficient_b0, &coefficient_b1, &coefficient_b2, &coefficient_a0, &coefficient_a1, &coefficient_a2, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_biquada_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_eq_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_eq self;
        asig_status status = asig_eq_init(&self, 8000, 17, &source, kind, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_eq_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_port_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_port self;
        asig_status status = asig_port_init(&self, 8000, 17, &source, (asig_sample)0.123, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_port_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_tone_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_tone self;
        asig_status status = asig_tone_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_tone_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_atone_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_atone self;
        asig_status status = asig_atone_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_atone_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_dc_block_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_dc_block self;
        asig_status status = asig_dc_block_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_dc_block_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_allpass_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_allpass self;
        asig_status status = asig_allpass_init(&self, 8000, 17, &source, (asig_sample)0.02, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_allpass_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_allpass2_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_allpass2 self;
        asig_status status = asig_allpass2_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_allpass2_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_phaser_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_phaser self;
        asig_status status = asig_phaser_init(&self, 8000, 17, &source, 4, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_phaser_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_vocoder_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_vocoder self;
        asig_status status = asig_vocoder_init(&self, 8000, 17, &source, &source, 3, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            asig_sample *previous = self.storage;
            int dimension = self.stages;
            assert(asig_vocoder_set_stages(&self, 0) == ASIG_INVALID_ARGUMENT);
            state.remaining = 0;
            assert(asig_vocoder_set_stages(&self, 512) == ASIG_OUT_OF_MEMORY);
            assert(self.storage == previous && self.stages == dimension);
            state.remaining = 100;
            assert(asig_vocoder_set_stages(&self, 512) == ASIG_OK);
            assert(self.stages == 512);
            asig_vocoder_process(&self);
            assert(asig_vocoder_set_stages(&self, 24) == ASIG_OK);
            assert(asig_vocoder_set_stages(&self, 513) == ASIG_OK);
            asig_vocoder_process(&self);
            assert(asig_vocoder_set_stages(&self, 1024) == ASIG_OK);
            asig_vocoder_process(&self);
        }

        asig_vocoder_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_svf_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_svf self;
        asig_status status = asig_svf_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_svf_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_svf2_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_svf2 self;
        asig_status status = asig_svf2_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_svf2_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_average_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_average self;
        asig_status status = asig_average_init(&self, 8000, 17, &source, 9, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            asig_sample *previous = self.storage;
            int dimension = self.size;
            assert(asig_average_set_size(&self, 0) == ASIG_INVALID_ARGUMENT);
            state.remaining = 0;
            assert(asig_average_set_size(&self, 5) == ASIG_OUT_OF_MEMORY);
            assert(self.storage == previous && self.size == dimension);
            state.remaining = 100;
            assert(asig_average_set_size(&self, 5) == ASIG_OK);
        }

        asig_average_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_reson_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_reson self;
        asig_status status = asig_reson_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_reson_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_resonx_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_resonx self;
        asig_status status = asig_resonx_init(&self, 8000, 17, &source, 3, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        if (status == ASIG_OK)
        {
            asig_sample *previous = self.storage;
            int dimension = self.stages;
            assert(asig_resonx_set_stages(&self, 0) == ASIG_INVALID_ARGUMENT);
            state.remaining = 0;
            assert(asig_resonx_set_stages(&self, 5) == ASIG_OUT_OF_MEMORY);
            assert(self.storage == previous && self.stages == dimension);
            state.remaining = 100;
            assert(asig_resonx_set_stages(&self, 5) == ASIG_OK);
        }

        asig_resonx_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_but_lp_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_but_lp self;
        asig_status status = asig_but_lp_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_but_lp_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_but_hp_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_but_hp self;
        asig_status status = asig_but_hp_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_but_hp_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_but_bp_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_but_bp self;
        asig_status status = asig_but_bp_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_but_bp_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_but_br_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_but_br self;
        asig_status status = asig_but_br_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_but_br_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_complex_res_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_complex_res self;
        asig_status status = asig_complex_res_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_complex_res_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_moog_lp_failures(void)
{
    int kind = 0;
    (void)kind;
    asig_sample samples[17] = {0};
    asig_stream source;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    for (int remaining = 0; remaining < 4; remaining++)
    {
        allocation_state state = {remaining, 0};
        asig_allocator allocator = {&state, allocate, resize, release};
        asig_moog_lp self;
        asig_status status = asig_moog_lp_init(&self, 8000, 17, &source, &allocator);
        assert(status == ASIG_OK || status == ASIG_OUT_OF_MEMORY);
        asig_moog_lp_destroy(&self);
        assert(state.live == 0);
    }
}

static void test_scheduling_and_configuration(void)
{
    asig_sample samples[34];
    for (int i = 0; i < 34; i++)
    {
        samples[i] = 0.2;
    }

    asig_stream source;
    asig_stream_init(&source, 34, samples, NULL, NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 17, 1) == ASIG_OK);
    {
        asig_biquad self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_biquad_init_from_server(&self, &server, &source, 0, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_biquad_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_biquad_init_from_server(&self, &server, &source, 0, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_biquad_destroy(&self);
        assert(asig_biquad_init_from_server(&self, &server, &source, 0, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_biquad_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_biquadx self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_biquadx_init_from_server(&self, &server, &source, 0, 3, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_biquadx_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_biquadx_init_from_server(&self, &server, &source, 0, 3, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_biquadx_destroy(&self);
        assert(asig_biquadx_init_from_server(&self, &server, &source, 0, 3, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_biquadx_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_biquada self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_biquada_init_from_server(
            &self,
            &server,
            &source,
            &source,
            &source,
            &source,
            &source,
            &source,
            &source,
            NULL
        ) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_biquada_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_biquada_init_from_server(
            &self,
            &server,
            &source,
            &source,
            &source,
            &source,
            &source,
            &source,
            &source,
            NULL
        ) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_biquada_destroy(&self);
        assert(asig_biquada_init_from_server(
            &self,
            &server,
            &source,
            &source,
            &source,
            &source,
            &source,
            &source,
            &source,
            NULL
        ) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_biquada_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_eq self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_eq_init_from_server(&self, &server, &source, 0, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_eq_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_eq_init_from_server(&self, &server, &source, 0, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_eq_destroy(&self);
        assert(asig_eq_init_from_server(&self, &server, &source, 0, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_eq_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_port self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_port_init_from_server(&self, &server, &source, (asig_sample)0.123, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_port_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_port_init_from_server(&self, &server, &source, (asig_sample)0.123, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_port_destroy(&self);
        assert(asig_port_init_from_server(&self, &server, &source, (asig_sample)0.123, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_port_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_tone self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_tone_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_tone_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_tone_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_tone_destroy(&self);
        assert(asig_tone_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_tone_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_atone self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_atone_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_atone_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_atone_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_atone_destroy(&self);
        assert(asig_atone_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_atone_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_dc_block self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_dc_block_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_dc_block_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_dc_block_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_dc_block_destroy(&self);
        assert(asig_dc_block_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_dc_block_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_allpass self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_allpass_init_from_server(&self, &server, &source, (asig_sample)0.02, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_allpass_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_allpass_init_from_server(&self, &server, &source, (asig_sample)0.02, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_allpass_destroy(&self);
        assert(asig_allpass_init_from_server(&self, &server, &source, (asig_sample)0.02, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_allpass_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_allpass2 self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_allpass2_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_allpass2_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_allpass2_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_allpass2_destroy(&self);
        assert(asig_allpass2_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_allpass2_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_phaser self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_phaser_init_from_server(&self, &server, &source, 4, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_phaser_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_phaser_init_from_server(&self, &server, &source, 4, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_phaser_destroy(&self);
        assert(asig_phaser_init_from_server(&self, &server, &source, 4, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_phaser_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_vocoder self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_vocoder_init_from_server(&self, &server, &source, &source, 3, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_vocoder_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_vocoder_init_from_server(&self, &server, &source, &source, 3, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_vocoder_destroy(&self);
        assert(asig_vocoder_init_from_server(&self, &server, &source, &source, 3, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_vocoder_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_svf self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_svf_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_svf_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_svf_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_svf_destroy(&self);
        assert(asig_svf_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_svf_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_svf2 self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_svf2_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_svf2_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_svf2_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_svf2_destroy(&self);
        assert(asig_svf2_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_svf2_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_average self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_average_init_from_server(&self, &server, &source, 9, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_average_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_average_init_from_server(&self, &server, &source, 9, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_average_destroy(&self);
        assert(asig_average_init_from_server(&self, &server, &source, 9, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_average_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_reson self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_reson_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_reson_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_reson_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_reson_destroy(&self);
        assert(asig_reson_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_reson_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_resonx self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_resonx_init_from_server(&self, &server, &source, 3, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_resonx_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_resonx_init_from_server(&self, &server, &source, 3, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_resonx_destroy(&self);
        assert(asig_resonx_init_from_server(&self, &server, &source, 3, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_resonx_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_but_lp self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_but_lp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_but_lp_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_but_lp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_but_lp_destroy(&self);
        assert(asig_but_lp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_but_lp_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_but_hp self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_but_hp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_but_hp_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_but_hp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_but_hp_destroy(&self);
        assert(asig_but_hp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_but_hp_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_but_bp self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_but_bp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_but_bp_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_but_bp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_but_bp_destroy(&self);
        assert(asig_but_bp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_but_bp_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_but_br self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_but_br_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_but_br_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_but_br_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_but_br_destroy(&self);
        assert(asig_but_br_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_but_br_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_complex_res self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_complex_res_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_complex_res_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_complex_res_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_complex_res_destroy(&self);
        assert(asig_complex_res_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_complex_res_destroy(&self);
        assert(server.stream_count == 0);
    }

    {
        asig_moog_lp self;
        assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
        assert(asig_moog_lp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 16000 && self.base.bufsize == 34);
        asig_moog_lp_destroy(&self);
        assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
        assert(asig_moog_lp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        assert(self.base.sr == 4000 && self.base.bufsize == 8);
        asig_moog_lp_destroy(&self);
        assert(asig_moog_lp_init_from_server(&self, &server, &source, NULL) == ASIG_OK);
        assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
        asig_stream_start(&self.base.stream, 1, 2, 0, 0);
        float output[17];
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_server_process(&server, output, NULL, NULL);
        assert(self.base.stream.active);
        for (int i = 0; i < 4; i++)
        {
            asig_server_process(&server, output, NULL, NULL);
        }

        assert(!self.base.stream.active);
        for (int i = 0; i < 17; i++)
        {
            assert(self.base.data[i] == 0);
        }

        asig_moog_lp_destroy(&self);
        assert(server.stream_count == 0);
    }

    asig_server_destroy(&server);
}

static void test_index_boundaries(void)
{
    asig_sample samples[17] = {0};
    asig_sample invalid[17];
    for (int i = 0; i < 17; i++)
    {
        invalid[i] = i % 3 == 0 ? NAN : i % 3 == 1 ? INFINITY : (asig_sample)1e30;
    }

    asig_stream source, control;
    asig_stream_init(&source, 17, samples, NULL, NULL);
    asig_stream_init(&control, 17, invalid, NULL, NULL);
    asig_allpass allpass;
    assert(asig_allpass_init(&allpass, 8000, 17, &source, 0, NULL) == ASIG_INVALID_ARGUMENT);
    asig_allpass_destroy(&allpass);
    assert(asig_allpass_init(&allpass, 8000, 17, &source, INFINITY, NULL) == ASIG_INVALID_ARGUMENT);
    asig_allpass_destroy(&allpass);
    assert(asig_allpass_init(&allpass, 8000, 17, &source, (asig_sample).02, NULL) == ASIG_OK);
    assert(asig_allpass_set_delay(&allpass, NAN, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_allpass_set_delay(&allpass, 0, &control) == ASIG_OK);
    asig_allpass_process(&allpass);
    asig_allpass_destroy(&allpass);
    asig_svf2 svf;
    assert(asig_svf2_init(&svf, 8000, 17, &source, NULL) == ASIG_OK);
    int invalid_order[] = {0, 10};
    assert(asig_svf2_set_order(&svf, invalid_order, 2) == ASIG_INVALID_ARGUMENT);
    assert(svf.order[1] == 1);
    assert(asig_svf2_set_type(&svf, NAN, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_svf2_set_type(&svf, 0, &control) == ASIG_OK);
    asig_svf2_process(&svf);
    asig_svf2_destroy(&svf);
    asig_phaser phaser;
    assert(asig_phaser_init(&phaser, 8000, 17, &source, 513, NULL) == ASIG_INVALID_ARGUMENT);
    asig_phaser_destroy(&phaser);
    assert(asig_phaser_init(&phaser, 8000, 17, &source, 512, NULL) == ASIG_OK);
    assert(asig_phaser_set_freq(&phaser, 0, &control) == ASIG_OK);
    asig_phaser_process(&phaser);
    asig_phaser_destroy(&phaser);
}

int main(void)
{
    test_scheduling_and_configuration();
    test_index_boundaries();

    test_biquad_failures();

    test_biquadx_failures();

    test_biquada_failures();

    test_eq_failures();

    test_port_failures();

    test_tone_failures();

    test_atone_failures();

    test_dc_block_failures();

    test_allpass_failures();

    test_allpass2_failures();

    test_phaser_failures();

    test_vocoder_failures();

    test_svf_failures();

    test_svf2_failures();

    test_average_failures();

    test_reson_failures();

    test_resonx_failures();

    test_but_lp_failures();

    test_but_hp_failures();

    test_but_bp_failures();

    test_but_br_failures();

    test_complex_res_failures();

    test_moog_lp_failures();

    return 0;
}
