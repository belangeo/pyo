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

/* Allocation accounting and deterministic failure injection. */
typedef struct
{
    int calls;
    int fail_at;
    int live;
} allocation_state;

static void *allocate(void *context, size_t size)
{
    allocation_state *state = context;
    if (state->calls++ == state->fail_at)
    {
        return NULL;
    }

    void *result = malloc(size);
    if (result)
    {
        state->live++;
    }

    return result;
}

static void *resize(void *context, void *pointer, size_t size)
{
    allocation_state *state = context;
    if (state->calls++ == state->fail_at)
    {
        return NULL;
    }

    void *result = realloc(pointer, size);
    if (result && !pointer)
    {
        state->live++;
    }

    return result;
}

static void release(void *context, void *pointer)
{
    allocation_state *state = context;
    if (pointer)
    {
        state->live--;
        free(pointer);
    }
}

static void near_value(asig_sample actual, double expected)
{
#ifdef ASIG_USE_DOUBLE
    double tolerance = 2e-12;
#else
    double tolerance = 2e-5;
#endif // ASIG_USE_DOUBLE
    assert(isfinite(actual));
    assert(fabs(actual - expected) <= tolerance * (1 + fabs(expected)));
}

/* Independent mathematical gain oracle for the three public gain laws. */
static double gain(int family, int channels, int channel, double position, double spread)
{
    if (channels == 1)
    {
        return 1;
    }

    if (position < 0)
    {
        position = 0;
    }

    if (family != 2 && channels == 2)
    {
        if (position > 1)
        {
            position = 1;
        }

        if (family == 0)
        {
            return channel ? sin(position * acos(-1) / 2) : cos(position * acos(-1) / 2);
        }

        return sqrt(channel ? position : 1-position);
    }

    if (family == 0)
    {
        if (position > 1)
        {
            position = 1;
        }

        if (spread < 0)
        {
            spread = 0;
        }

        if (spread > 1)
        {
            spread = 1;
        }

        return pow(cos((position - channel/(double)channels) * 2*acos(-1))*.5+.5,
                   20-sqrt(spread)*20+.1);
    }

    if (family == 2 && position > channels-1)
    {
        position = channels-1;
    }

    int first = 0, second = 1;
    double fraction;
    if (family == 2)
    {
        first = (int)position;
        if (first >= channels-1)
        {
            first = channels-2;
        }

        second = first+1;
        fraction = position-first;
    }
    else
    {
        double minimum = 0;
        for (int j = channels; j > 0; j--)
        {
            minimum = (j-1)/(double)channels;
            if (position > minimum)
            {
                first = j-1;
                second = j == channels ? 0 : j;
                break;
            }
        }

        fraction = (position-minimum)*channels;
    }

    if (fraction < 0)
    {
        fraction = 0;
    }

    if (fraction > 1)
    {
        fraction = 1;
    }

    return channel == first ? sqrt(1-fraction) : channel == second ? sqrt(fraction) : 0;
}

static void test_panners(double sample_rate, int frames, int channels)
{
    asig_sample samples[64], positions[64], spreads[64], controls[64];
    for (int i = 0; i < frames; i++)
    {
        samples[i] = (asig_sample)(sin(i*.37)*.3);
        positions[i] = (asig_sample)(-.1+i*.043);
        spreads[i] = (asig_sample)(.2+i*.01);
        controls[i] = (asig_sample)(.3+i*.001);
    }

    asig_stream input, position, spread, control;
    asig_stream_init(&input, frames, samples, NULL, NULL);
    asig_stream_init(&position, frames, positions, NULL, NULL);
    asig_stream_init(&spread, frames, spreads, NULL, NULL);
    asig_stream_init(&control, frames, controls, NULL, NULL);
    allocation_state state = {0, -1, 0};
    asig_allocator allocator = {&state, allocate, resize, release};
    asig_panner panner;
    asig_s_panner s_panner;
    asig_switcher switcher;
    assert(asig_panner_init(&panner, sample_rate, frames, &input, channels, &allocator) == ASIG_OK);
    assert(asig_s_panner_init(&s_panner, sample_rate, frames, &input, channels, &allocator) == ASIG_OK);
    assert(asig_switcher_init(&switcher, sample_rate, frames, &input, channels, &allocator) == ASIG_OK);
    for (int mode = 0; mode < 4; mode++)
    {
        assert(asig_panner_set_pan(&panner, .27, mode & 1 ? &position : NULL) == ASIG_OK);
        assert(asig_panner_set_spread(&panner, .63, mode & 2 ? &spread : NULL) == ASIG_OK);
        assert(asig_s_panner_set_pan(&s_panner, .27, mode & 1 ? &position : NULL) == ASIG_OK);
        assert(asig_switcher_set_voice(&switcher, .27, mode & 1 ? &position : NULL) == ASIG_OK);
        int calls = state.calls;
        asig_panner_process(&panner);
        asig_s_panner_process(&s_panner);
        asig_switcher_process(&switcher);
        assert(calls == state.calls);
        for (int channel = 0; channel < channels; channel++)
        {
            for (int i = 0; i < frames; i++)
            {
                double pan = mode & 1 ? positions[i] : (asig_sample).27;
                double spd = mode & 2 ? spreads[i] : (asig_sample).63;
                size_t index = (size_t)channel*frames+i;
                near_value(panner.base.samples[index], samples[i]*gain(0,channels,channel,pan,spd));
                /* Scalar transitions preserve the previous active-pair cleanup; use fresh blocks for the oracle. */
                if (!(mode == 2 && channels > 2))
                {
                    near_value(s_panner.base.samples[index], samples[i]*gain(1,channels,channel,pan,spd));
                    near_value(switcher.base.samples[index], samples[i]*gain(2,channels,channel,pan,spd));
                }
            }
        }
    }

    asig_pan view;
    asig_s_pan s_view;
    asig_switch switch_view;
    assert(asig_pan_init(&view, &panner, 0, &allocator) == ASIG_OK);
    assert(asig_s_pan_init(&s_view, &s_panner, 0, &allocator) == ASIG_OK);
    assert(asig_switch_init(&switch_view, &switcher, 0, &allocator) == ASIG_OK);
    for (int mul_mode = 0; mul_mode < 3; mul_mode++)
    {
        for (int add_mode = 0; add_mode < 3; add_mode++)
        {
            asig_object *base = &view.output.base;
            if (mul_mode == 0)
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

            if (add_mode == 0)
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

            int calls = state.calls;
            asig_pan_process(&view);
            assert(calls == state.calls);
            for (int i = 0; i < frames; i++)
            {
                asig_sample scale = mul_mode ? controls[i] : (asig_sample).7;
                asig_sample offset = add_mode ? controls[i] : (asig_sample).01;
                asig_sample expected = mul_mode == 2 ? panner.base.samples[i]/scale : scale*panner.base.samples[i];
                expected = add_mode == 2 ? expected-offset : expected+offset;
                near_value(base->data[i], expected);
            }
        }
    }

    asig_s_pan_process(&s_view);
    asig_switch_process(&switch_view);
    for (int i = 0; i < frames; i++)
    {
        assert(s_view.output.base.data[i] == s_panner.base.samples[i]);
        assert(switch_view.output.base.data[i] == switcher.base.samples[i]);
    }

    asig_pan invalid;
    assert(asig_pan_init(&invalid, &panner, (size_t)channels, &allocator) == ASIG_INVALID_ARGUMENT);
    asig_pan_destroy(&invalid);
    asig_pan_destroy(&view);
    asig_s_pan_destroy(&s_view);
    asig_switch_destroy(&switch_view);
    asig_panner_destroy(&panner);
    asig_s_panner_destroy(&s_panner);
    asig_switcher_destroy(&switcher);
    assert(state.live == 0);
}

static void test_selector_and_voices(void)
{
    asig_sample a[] = {1,2,3,4,5,6,7};
    asig_sample b[] = {7,6,5,4,3,2,1};
    asig_sample positions[] = {-.1,0,.2,.5,.9,1,1.2};
    asig_sample triggers[] = {1,1,1,1,1,1,0};
    asig_sample release_a[] = {0,0,0,1,0,0,0};
    asig_sample release_b[] = {0,0,0,0,1,0,0};
    asig_stream sa,sb,voice,input,ra,rb;
    asig_stream_init(&sa,7,a,NULL,NULL);
    asig_stream_init(&sb,7,b,NULL,NULL);
    asig_stream_init(&voice,7,positions,NULL,NULL);
    asig_stream_init(&input,7,triggers,NULL,NULL);
    asig_stream_init(&ra,7,release_a,NULL,NULL);
    asig_stream_init(&rb,7,release_b,NULL,NULL);
    const asig_stream *sources[] = {&sa,&sb};
    asig_selector selector;
    assert(asig_selector_init(&selector,48000,7,sources,2,NULL) == ASIG_OK);
    assert(asig_selector_set_voice(&selector,0,&voice) == ASIG_OK);
    for (int mode = 0; mode < 2; mode++)
    {
        asig_selector_set_mode(&selector,mode);
        asig_selector_process(&selector);
        for (int i = 0; i < 7; i++)
        {
            double position = fmin(1,fmax(0,positions[i]));
            double expected = a[i]*(mode ? 1-position : sqrt(1-position))+b[i]*(mode ? position : sqrt(position));
            near_value(selector.base.data[i],expected);
        }
    }

    assert(asig_selector_set_sources(&selector,sources,1) == ASIG_INVALID_ARGUMENT);
    assert(selector.source_count == 2);
    asig_selector_destroy(&selector);
    const asig_stream *releases[] = {&ra,&rb};
    asig_voice_manager manager;
    assert(asig_voice_manager_init(&manager,48000,7,&input,releases,2,NULL) == ASIG_OK);
    asig_voice_manager_process(&manager);
    int expected[] = {0,1,-1,0,1,-1,-1};
    for (int i = 0; i < 7; i++)
    {
        assert(manager.base.data[i] == expected[i]);
    }

    assert(asig_voice_manager_set_sources(&manager,NULL,0) == ASIG_OK);
    asig_voice_manager_process(&manager);
    for (int i = 0; i < 7; i++)
    {
        assert(manager.base.data[i] == -1);
    }

    asig_voice_manager_destroy(&manager);
}

static void test_mixer(void)
{
    asig_sample a[7] = {1,1,1,1,1,1,1};
    asig_stream input;
    asig_stream_init(&input,7,a,NULL,NULL);
    allocation_state state = {0,-1,0};
    asig_allocator allocator = {&state,allocate,resize,release};
    asig_mixer mixer;
    assert(asig_mixer_init(&mixer,8000,7,2,.001,&allocator) == ASIG_OK);
    assert(mixer.time_step == 8);
    assert(asig_mixer_set_input(&mixer,5,&input) == ASIG_OK);
    assert(asig_mixer_set_input(&mixer,2,&input) == ASIG_OK);
    assert(asig_mixer_set_amp(&mixer,5,0,.8) == ASIG_OK);
    assert(asig_mixer_set_amp(&mixer,2,0,-.4) == ASIG_OK);
    asig_mixer_voice view;
    assert(asig_mixer_voice_init(&view,&mixer,0,&allocator) == ASIG_OK);
    int calls = state.calls;
    asig_mixer_process(&mixer);
    asig_mixer_voice_process(&view);
    assert(calls == state.calls);
    for (int i = 0; i < 7; i++)
    {
        near_value(view.output.base.data[i],.05*(i+1));
    }

    assert(asig_mixer_set_time(&mixer,0) == ASIG_OK);
    asig_mixer_process(&mixer);
    for (int i = 0; i < 7; i++)
    {
        near_value(mixer.base.samples[i],.4);
    }

    assert(asig_mixer_set_amp(&mixer,5,0,-.2) == ASIG_OK);
    asig_mixer_process(&mixer);
    near_value(mixer.base.samples[0],-.6);
    assert(asig_mixer_set_input(&mixer,5,&input) == ASIG_OK);
    asig_mixer_process(&mixer);
    near_value(mixer.base.samples[0],-.4);
    assert(asig_mixer_remove_input(&mixer,2) == ASIG_OK);
    assert(asig_mixer_remove_input(&mixer,2) == ASIG_INVALID_ARGUMENT);
    assert(asig_mixer_set_time(&mixer,NAN) == ASIG_INVALID_ARGUMENT);
    assert(asig_mixer_set_time(&mixer,-1) == ASIG_INVALID_ARGUMENT);
    assert(asig_mixer_set_amp(&mixer,5,2,.3) == ASIG_INVALID_ARGUMENT);
    asig_mixer_voice_destroy(&view);
    asig_mixer_destroy(&mixer);
    assert(state.live == 0);
}

static void test_failures(void)
{
    asig_sample samples[7] = {0};
    asig_stream source;
    asig_stream_init(&source,7,samples,NULL,NULL);
    const asig_stream *sources[] = {&source,&source};
    for (int fail = 0; fail < 5; fail++)
    {
        allocation_state state = {0,fail,0};
        asig_allocator allocator = {&state,allocate,resize,release};
        asig_panner panner;
        asig_status status = asig_panner_init(&panner,48000,7,&source,3,&allocator);
        assert(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_panner_destroy(&panner);
        assert(state.live == 0);
        state.calls = 0;
        asig_s_panner s_panner;
        status = asig_s_panner_init(&s_panner,48000,7,&source,3,&allocator);
        assert(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_s_panner_destroy(&s_panner);
        assert(state.live == 0);
        state.calls = 0;
        asig_switcher switcher;
        status = asig_switcher_init(&switcher,48000,7,&source,3,&allocator);
        assert(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_switcher_destroy(&switcher);
        assert(state.live == 0);
        state.calls = 0;
        asig_voice_manager manager;
        status = asig_voice_manager_init(&manager,48000,7,&source,sources,2,&allocator);
        assert(status == (fail < 3 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_voice_manager_destroy(&manager);
        assert(state.live == 0);
        state.calls = 0;
        asig_selector selector;
        status = asig_selector_init(&selector,48000,7,sources,2,&allocator);
        assert(status == (fail < 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        asig_selector_destroy(&selector);
        assert(state.live == 0);
        state.calls = 0;
        asig_mixer mixer;
        status = asig_mixer_init(&mixer,48000,7,3,.025,&allocator);
        if (status == ASIG_OK)
        {
            status = asig_mixer_set_input(&mixer,9,&source);
            assert(status == (fail == 2 ? ASIG_OUT_OF_MEMORY : ASIG_OK));
        }
        else
        {
            assert(fail < 2 && status == ASIG_OUT_OF_MEMORY);
        }

        asig_mixer_destroy(&mixer);
        assert(state.live == 0);
    }
}

static void test_snapshots_and_scheduling(void)
{
    asig_sample samples[36];
    for (int i = 0; i < 36; i++)
    {
        samples[i] = .25;
    }

    asig_stream input;
    asig_stream_init(&input,36,samples,NULL,NULL);
    asig_server server;
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,8000,18,2) == ASIG_OK);
    for (int factor = -2; factor <= 2; factor += 4)
    {
        assert(asig_server_begin_resampling(&server,factor) == ASIG_OK);
        asig_panner producer;
        assert(asig_panner_init_from_server(&producer,&server,&input,2,NULL) == ASIG_OK);
        asig_server_end_resampling(&server);
        asig_pan view;
        assert(asig_pan_init(&view,&producer,0,NULL) == ASIG_OK);
        assert(view.output.base.sr == (factor == 2 ? 16000 : 4000));
        assert(view.output.base.bufsize == (factor == 2 ? 36 : 9));
        asig_pan_destroy(&view);
        asig_panner_destroy(&producer);
    }

    asig_panner producer;
    assert(asig_panner_init_from_server(&producer,&server,&input,2,NULL) == ASIG_OK);
    asig_pan view;
    assert(asig_pan_init(&view,&producer,0,NULL) == ASIG_OK);
    assert(asig_server_add(&server,&producer.base.stream) == ASIG_OK);
    assert(asig_server_add(&server,&view.output.base.stream) == ASIG_OK);
    asig_stream_start(&producer.base.stream,1,2,0,0);
    asig_object_play(&view.output.base);
    float output[36];
    asig_server_process(&server,output,NULL,NULL);
    assert(view.output.base.data[0] == 0);
    asig_server_process(&server,output,NULL,NULL);
    assert(view.output.base.data[0] > 0);
    asig_sample previous = view.output.base.data[0];
    asig_server_process(&server,output,NULL,NULL);
    assert(!producer.base.stream.active && view.output.base.stream.active);
    asig_server_process(&server,output,NULL,NULL);
    assert(view.output.base.data[0] == previous);
    asig_pan_destroy(&view);
    asig_panner_destroy(&producer);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);
}

static void test_update_rollback(void)
{
    asig_sample samples[7] = {1,1,1,1,1,1,1};
    asig_stream input;
    asig_stream_init(&input,7,samples,NULL,NULL);
    const asig_stream *sources[] = {&input,&input};
    allocation_state state = {0,-1,0};
    asig_allocator allocator = {&state,allocate,resize,release};
    asig_selector selector;
    assert(asig_selector_init(&selector,48000,7,sources,2,&allocator) == ASIG_OK);
    const asig_stream **previous = selector.sources;
    state.fail_at = state.calls;
    assert(asig_selector_set_sources(&selector,sources,2) == ASIG_OUT_OF_MEMORY);
    assert(selector.sources == previous);
    asig_selector_process(&selector);
    assert(selector.base.data[0] == 1);
    asig_selector_destroy(&selector);
    assert(state.live == 0);
    for (int offset = 0; offset < 2; offset++)
    {
        state.fail_at = -1;
        asig_voice_manager manager;
        assert(asig_voice_manager_init(&manager,48000,7,&input,sources,2,&allocator) == ASIG_OK);
        manager.voices[0] = 1;
        previous = manager.sources;
        state.fail_at = state.calls + offset;
        assert(asig_voice_manager_set_sources(&manager,sources,2) == ASIG_OUT_OF_MEMORY);
        assert(manager.sources == previous && manager.voices[0] == 1);
        asig_voice_manager_destroy(&manager);
        assert(state.live == 0);
    }

    state.fail_at = -1;
    asig_mixer mixer;
    assert(asig_mixer_init(&mixer,48000,7,2,0,&allocator) == ASIG_OK);
    assert(asig_mixer_set_input(&mixer,1,&input) == ASIG_OK);
    assert(asig_mixer_set_amp(&mixer,1,0,.5) == ASIG_OK);
    state.fail_at = state.calls;
    assert(asig_mixer_set_input(&mixer,2,&input) == ASIG_OUT_OF_MEMORY);
    asig_mixer_process(&mixer);
    near_value(mixer.base.samples[0],.5);
    asig_mixer_voice view;
    state.fail_at = state.calls;
    assert(asig_mixer_voice_init(&view,&mixer,0,&allocator) == ASIG_OUT_OF_MEMORY);
    asig_mixer_voice_destroy(&view);
    asig_mixer_destroy(&mixer);
    assert(state.live == 0);
}

int main(int argc, char **argv)
{
    /* Run one existing contract independently when selected by its processor unit. */
    if (argc == 2)
    {
        if (strcmp(argv[1], "multi_output") == 0)
        {
            test_failures();

            return 0;
        }

        if (strcmp(argv[1], "voice_manager") == 0)
        {
            test_selector_and_voices();

            return 0;
        }

        return 1;
    }

    const double rates[] = {8000,44100,48000};
    const int sizes[] = {1,7,64};
    const int channels[] = {1,2,5};
    for (int r = 0; r < 3; r++)
    {
        for (int f = 0; f < 3; f++)
        {
            for (int c = 0; c < 3; c++)
            {
                test_panners(rates[r],sizes[f],channels[c]);
            }
        }
    }

    test_selector_and_voices();
    test_mixer();
    test_failures();
    test_update_rollback();
    test_snapshots_and_scheduling();

    return 0;
}
