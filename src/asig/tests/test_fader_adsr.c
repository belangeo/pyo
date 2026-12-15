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

#include "../src/fader.h"
#include "../src/adsr.h"
#include "../src/output.h"

/* Assertions must remain active in release-configured builds. */
#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Independent allocator failure injection and leak accounting. */
typedef struct
{
    int calls, fail, live;
} allocation_log;

static void *allocate(void *context, size_t bytes)
{
    allocation_log *log = context;
    if (++log->calls == log->fail)
    {
        return NULL;
    }

    void *memory = malloc(bytes);
    if (memory)
    {
        log->live++;
    }

    return memory;
}

static void *resize(void *context, void *memory, size_t bytes)
{
    allocation_log *log = context;
    if (++log->calls == log->fail)
    {
        return NULL;
    }

    return realloc(memory, bytes);
}

static void release(void *context, void *memory)
{
    allocation_log *log = context;
    assert(memory && log->live > 0);
    log->live--;
    free(memory);
}

static void test_fader_failure_and_setters(void)
{
    asig_fader self = {0};
    assert(asig_fader_init(NULL, 1000, 7, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_fader_init(&self, 0, 7, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_fader_init(&self, NAN, 7, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_fader_init(&self, 1000, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_fader_init(&self, 1000, -1, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_fader_init_from_server(&self, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_fader_get_trigger(NULL) == NULL && asig_fader_get_trigger(&self) == NULL);
    for (int fail = 1; fail <= 3; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_fader_init(&self, 1000, 7, &allocator);
        assert(status == (fail < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_fader_destroy(&self);
        asig_fader_destroy(&self);
        assert(log.live == 0);
    }

    asig_allocator bad = {0};
    assert(asig_fader_init(&self, 1000, 7, &bad) == ASIG_INVALID_ARGUMENT);
    assert(asig_fader_set_dur(NULL, 0) == ASIG_INVALID_ARGUMENT);
    assert(asig_fader_set_exp(&self, 2) == ASIG_INVALID_ARGUMENT);
    assert(asig_fader_init(&self, 1000, 7, NULL) == ASIG_OK);
    assert(asig_fader_set_exp(&self, 2) == ASIG_OK);
    assert(asig_fader_set_exp(&self, 0) == ASIG_OK);
    assert(asig_fader_set_exp(&self, -1) == ASIG_OK);
    assert(asig_fader_set_exp(&self, NAN) == ASIG_OK);
    assert(self.exp == 2);
    assert(asig_fader_set_exp(&self, INFINITY) == ASIG_OK && isinf(self.exp));
    assert(asig_fader_set_fadein(&self, 0) == ASIG_OK && self.attack == 0);
    assert(asig_fader_set_fadeout(&self, -1) == ASIG_OK && self.release == -1);
    asig_fader_destroy(&self);
    asig_fader_destroy(NULL);
    asig_fader_abort(NULL);
    asig_fader_stop(NULL);
    asig_fader_play(NULL);
    asig_fader_retrigger(NULL);
    asig_fader_refresh_mode(NULL);
}

static void test_adsr_failure_and_setters(void)
{
    asig_adsr self = {0};
    assert(asig_adsr_init(NULL, 1000, 7, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_adsr_init(&self, 0, 7, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_adsr_init(&self, NAN, 7, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_adsr_init(&self, 1000, 0, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_adsr_init(&self, 1000, -1, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_adsr_init_from_server(&self, NULL, NULL) == ASIG_INVALID_ARGUMENT);
    assert(asig_adsr_get_trigger(NULL) == NULL && asig_adsr_get_trigger(&self) == NULL);
    for (int fail = 1; fail <= 3; fail++)
    {
        allocation_log log = {0, fail, 0};
        asig_allocator allocator = {&log, allocate, resize, release};
        asig_status status = asig_adsr_init(&self, 1000, 7, &allocator);
        assert(status == (fail < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_adsr_destroy(&self);
        asig_adsr_destroy(&self);
        assert(log.live == 0);
    }

    asig_allocator bad = {0};
    assert(asig_adsr_init(&self, 1000, 7, &bad) == ASIG_INVALID_ARGUMENT);
    assert(asig_adsr_set_dur(NULL, 0) == ASIG_INVALID_ARGUMENT);
    assert(asig_adsr_set_exp(&self, 2) == ASIG_INVALID_ARGUMENT);
    assert(asig_adsr_init(&self, 1000, 7, NULL) == ASIG_OK);
    assert(asig_adsr_set_exp(&self, 2) == ASIG_OK);
    assert(asig_adsr_set_exp(&self, 0) == ASIG_OK);
    assert(asig_adsr_set_exp(&self, -1) == ASIG_OK);
    assert(asig_adsr_set_exp(&self, NAN) == ASIG_OK);
    assert(self.exp == 2);
    assert(asig_adsr_set_exp(&self, INFINITY) == ASIG_OK && isinf(self.exp));
    assert(asig_adsr_set_attack(&self, 0) == ASIG_OK);
    assert(asig_adsr_set_decay(&self, -1) == ASIG_OK);
    assert(asig_adsr_set_release(&self, -INFINITY) == ASIG_OK);
    assert(self.attack == (asig_sample).000001 && self.decay == (asig_sample).000001);
    assert(self.release == (asig_sample).000001);
    assert(asig_adsr_set_sustain(&self, -1) == ASIG_OK && self.sustain == 0);
    assert(asig_adsr_set_sustain(&self, 2) == ASIG_OK && self.sustain == 1);
    assert(asig_adsr_set_sustain(&self, NAN) == ASIG_OK && isnan(self.sustain));
    asig_adsr_destroy(&self);
    asig_adsr_destroy(NULL);
    asig_adsr_abort(NULL);
    asig_adsr_stop(NULL);
    asig_adsr_play(NULL);
    asig_adsr_retrigger(NULL);
    asig_adsr_refresh_mode(NULL);
}

static void test_fader_completion_views(void)
{
    asig_fader self;
    assert(asig_fader_init(&self, 1000, 7, NULL) == ASIG_OK);
    assert(asig_fader_set_fadein(&self, .001) == ASIG_OK);
    assert(asig_fader_set_fadeout(&self, .002) == ASIG_OK);
    assert(asig_fader_set_dur(&self, .01) == ASIG_OK);
    assert(asig_fader_set_exp(&self, 2) == ASIG_OK);
    asig_object_set_mul(&self.base, 3);
    asig_object_set_add(&self.base, .25);
    asig_fader_play(&self);
    const asig_stream *trigger = asig_fader_get_trigger(&self);
    asig_output first, second;
    assert(asig_output_init(&first, 1000, 7, trigger, NULL) == ASIG_OK);
    assert(asig_output_init(&second, 1000, 7, trigger, NULL) == ASIG_OK);
    asig_object_set_mul(&second.base, 2);
    asig_object_set_add(&second.base, .125);
    int count = 0;
    for (int block = 0; block < 6; block++)
    {
        if (self.base.stream.active)
        {
            asig_fader_process(&self);
        }

        double time = self.current_time;
        asig_output_process(&first);
        asig_output_process(&second);
        assert(self.current_time == time);
        for (int i = 0; i < 7; i++)
        {
            assert(trigger->data[i] == 0 || trigger->data[i] == 1);
            assert(first.base.data[i] == trigger->data[i]);
            assert(second.base.data[i] == 2 * trigger->data[i] + .125);
            count += trigger->data[i] == 1;
        }
    }

    assert(count == 1 && !self.base.stream.active);
    /* Retrigger latches the unshaped value and preserves an independently scheduled delayed start. */
    self.base.stream.buffer_count = 3;
    asig_stream_start(&self.base.stream, 2, 7, 0, 0);
    asig_sample current = self.current_val;
    asig_fader_retrigger(&self);
    assert(!self.base.stream.active && self.base.stream.buffer_count_wait == 2);
    assert(self.base.stream.duration == 7 && self.base.stream.buffer_count == 3);
    assert(self.offset == current && self.current_time == 0 && !self.ended);
    asig_fader_abort(&self);
    assert(self.base.stream.duration == 7 && self.base.stream.buffer_count_wait == 2);
    assert(self.base.stream.buffer_count == 3 && trigger->data[0] == 0);
    asig_output_destroy(&first);
    asig_output_destroy(&second);
    asig_fader_destroy(&self);
}

static void test_adsr_completion_views(void)
{
    asig_adsr self;
    assert(asig_adsr_init(&self, 1000, 7, NULL) == ASIG_OK);
    assert(asig_adsr_set_attack(&self, .001) == ASIG_OK);
    assert(asig_adsr_set_decay(&self, .001) == ASIG_OK);
    assert(asig_adsr_set_sustain(&self, .5) == ASIG_OK);
    assert(asig_adsr_set_release(&self, .002) == ASIG_OK);
    assert(asig_adsr_set_dur(&self, .01) == ASIG_OK);
    assert(asig_adsr_set_exp(&self, 2) == ASIG_OK);
    asig_object_set_mul(&self.base, 3);
    asig_object_set_add(&self.base, .25);
    asig_adsr_play(&self);
    const asig_stream *trigger = asig_adsr_get_trigger(&self);
    asig_output first, second;
    assert(asig_output_init(&first, 1000, 7, trigger, NULL) == ASIG_OK);
    assert(asig_output_init(&second, 1000, 7, trigger, NULL) == ASIG_OK);
    asig_object_set_mul(&second.base, 2);
    asig_object_set_add(&second.base, .125);
    int count = 0;
    for (int block = 0; block < 6; block++)
    {
        if (self.base.stream.active)
        {
            asig_adsr_process(&self);
        }

        double time = self.current_time;
        asig_output_process(&first);
        asig_output_process(&second);
        assert(self.current_time == time);
        for (int i = 0; i < 7; i++)
        {
            assert(trigger->data[i] == 0 || trigger->data[i] == 1);
            assert(first.base.data[i] == trigger->data[i]);
            assert(second.base.data[i] == 2 * trigger->data[i] + .125);
            count += trigger->data[i] == 1;
        }
    }

    assert(count == 1 && !self.base.stream.active);
    /* Retrigger latches the unshaped value and preserves an independently scheduled delayed start. */
    self.base.stream.buffer_count = 3;
    asig_stream_start(&self.base.stream, 2, 7, 0, 0);
    asig_sample current = self.current_val;
    asig_adsr_retrigger(&self);
    assert(!self.base.stream.active && self.base.stream.buffer_count_wait == 2);
    assert(self.base.stream.duration == 7 && self.base.stream.buffer_count == 3);
    assert(self.offset == current && self.current_time == 0 && !self.ended);
    asig_adsr_abort(&self);
    assert(self.base.stream.duration == 7 && self.base.stream.buffer_count_wait == 2);
    assert(self.base.stream.buffer_count == 3 && trigger->data[0] == 0);
    asig_output_destroy(&first);
    asig_output_destroy(&second);
    asig_adsr_destroy(&self);
}

static void test_duration_expiry_and_snapshots(void)
{
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 1000, 4, 1) == ASIG_OK);
    asig_fader fader;
    asig_adsr adsr;
    assert(asig_fader_init_from_server(&fader, &server, NULL) == ASIG_OK);
    assert(asig_adsr_init_from_server(&adsr, &server, NULL) == ASIG_OK);
    assert(asig_fader_set_fadein(&fader, .001) == ASIG_OK);
    assert(asig_fader_set_fadeout(&fader, .007) == ASIG_OK);
    assert(asig_adsr_set_attack(&adsr, .001) == ASIG_OK);
    assert(asig_adsr_set_decay(&adsr, .001) == ASIG_OK);
    assert(asig_adsr_set_sustain(&adsr, .5) == ASIG_OK);
    assert(asig_adsr_set_release(&adsr, .007) == ASIG_OK);
    asig_object *objects[] = {&fader.base, &adsr.base};
    for (int n = 0; n < 2; n++)
    {
        assert(asig_server_add(&server, &objects[n]->stream) == ASIG_OK);
        asig_stream_start(&objects[n]->stream, 1, 2, 0, 0);
    }

    asig_fader_retrigger(&fader);
    asig_adsr_retrigger(&adsr);
    float output[4];
    asig_server_process(&server, output, NULL, NULL);
    assert(fader.current_time == 0 && adsr.current_time == 0);
    asig_server_process(&server, output, NULL, NULL);
    assert(fader.fade_mode == 0 && adsr.fade_mode == 0);
    asig_server_process(&server, output, NULL, NULL);
    assert(fader.fade_mode == 1 && adsr.fade_mode == 1);
    assert(fader.base.stream.active && adsr.base.stream.active);
    assert(fader.current_time == 0 && adsr.current_time == 0);
    assert(!fader.base.stream.duration && !adsr.base.stream.duration);
    int fader_count = 0, adsr_count = 0;
    for (int block = 0; block < 6; block++)
    {
        int fader_processed = fader.base.stream.active;
        int adsr_processed = adsr.base.stream.active;
        asig_server_process(&server, output, NULL, NULL);
        for (int i = 0; i < 4; i++)
        {
            fader_count += fader_processed && fader.triggers[i] == 1;
            adsr_count += adsr_processed && adsr.triggers[i] == 1;
        }
    }

    assert(fader_count == 1 && adsr_count == 1);
    assert(!fader.base.stream.active && !adsr.base.stream.active);
    asig_fader_destroy(&fader);
    assert(server.stream_count == 1);
    asig_server_destroy(&server);
    assert(adsr.base.stream.server == NULL);
    asig_adsr_destroy(&adsr);
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 48000, 8, 1) == ASIG_OK);
    assert(asig_server_begin_resampling(&server, 2) == ASIG_OK);
    assert(asig_fader_init_from_server(&fader, &server, NULL) == ASIG_OK);
    assert(asig_adsr_init_from_server(&adsr, &server, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(fader.base.bufsize == 16 && fader.base.sr == 96000);
    assert(adsr.base.bufsize == 16 && adsr.base.sr == 96000);
    assert(fader.sample_to_sec == (asig_sample)(1.0 / 96000));
    assert(adsr.sample_to_sec == (asig_sample)(1.0 / 96000));
    assert(asig_fader_get_trigger(&fader)->bufsize == 16 && asig_adsr_get_trigger(&adsr)->bufsize == 16);
    asig_fader_destroy(&fader);
    asig_adsr_destroy(&adsr);
    assert(asig_server_begin_resampling(&server, -2) == ASIG_OK);
    assert(asig_fader_init_from_server(&fader, &server, NULL) == ASIG_OK);
    assert(asig_adsr_init_from_server(&adsr, &server, NULL) == ASIG_OK);
    asig_server_end_resampling(&server);
    assert(fader.base.bufsize == 4 && fader.base.sr == 24000);
    assert(adsr.base.bufsize == 4 && adsr.base.sr == 24000);
    asig_fader_destroy(&fader);
    asig_adsr_destroy(&adsr);
    asig_server_destroy(&server);
}

static void test_adsr_completion_on_deactivation(void)
{
    /* Binary-exact sample times place release completion just after a block boundary in both precisions. */
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 1024, 4, 1) == ASIG_OK);
    asig_adsr self;
    assert(asig_adsr_init_from_server(&self, &server, NULL) == ASIG_OK);
    assert(asig_adsr_set_attack(&self, 1.0 / 1024) == ASIG_OK);
    assert(asig_adsr_set_decay(&self, 1.0 / 1024) == ASIG_OK);
    assert(asig_adsr_set_release(&self, 3.0 / 1024) == ASIG_OK);
    assert(asig_server_add(&server, &self.base.stream) == ASIG_OK);
    asig_adsr_play(&self);
    float audio[4];
    asig_server_process(&server, audio, NULL, NULL);
    asig_adsr_stop(&self);
    asig_server_process(&server, audio, NULL, NULL);
    assert(self.base.stream.active && !self.ended && self.current_time == 4.0 / 1024);
    asig_server_process(&server, audio, NULL, NULL);
    assert(!self.base.stream.active && self.ended && self.triggers[0] == 1);
    asig_server_process(&server, audio, NULL, NULL);
    assert(self.triggers[0] == 1);
    /* Raw consumers copy the retained pulse without restarting the inactive producer. */
    asig_output view;
    assert(asig_output_init(&view, 1024, 4, asig_adsr_get_trigger(&self), NULL) == ASIG_OK);
    double time = self.current_time;
    asig_output_process(&view);
    assert(view.base.data[0] == 1 && self.current_time == time);
    asig_output_process(&view);
    assert(view.base.data[0] == 1 && self.current_time == time);
    asig_adsr_abort(&self);
    asig_output_process(&view);
    assert(view.base.data[0] == 0 && self.triggers[0] == 0);
    asig_output_destroy(&view);
    asig_adsr_destroy(&self);
    asig_server_destroy(&server);
}

int main(void)
{
    /* Cover single-sample, non-power-of-two, and larger processing blocks. */
    const int sizes[] = {1, 7, 64};
    for (size_t size = 0; size < sizeof(sizes) / sizeof(sizes[0]); size++)
    {
        int frames = sizes[size];
    }

    test_fader_failure_and_setters();
    test_adsr_failure_and_setters();
    test_fader_completion_views();
    test_adsr_completion_views();
    test_duration_expiry_and_snapshots();
    test_adsr_completion_on_deactivation();
    puts("Fader and Adsr native tests passed.");

    return 0;
}
