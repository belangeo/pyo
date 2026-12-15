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

#include <asig.h>

#include <assert.h>
#include <math.h>

int main(void)
{
    asig_sample samples[7] = {.1,.2,.3,.4,.5,.6,.7};
    asig_stream input;
    asig_stream_init(&input, 7, samples, NULL, NULL);
    asig_server server;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 7, 2) == ASIG_OK);
    asig_panner panner;
    asig_s_panner s_panner;
    asig_switcher switcher;
    asig_mixer mixer;
    assert(asig_panner_init_from_server(&panner, &server, &input, 4, NULL) == ASIG_OK);
    assert(asig_s_panner_init_from_server(&s_panner, &server, &input, 4, NULL) == ASIG_OK);
    assert(asig_switcher_init_from_server(&switcher, &server, &input, 4, NULL) == ASIG_OK);
    assert(asig_mixer_init_from_server(&mixer, &server, 2, .001, NULL) == ASIG_OK);
    assert(asig_mixer_set_input(&mixer, 1, &input) == ASIG_OK);
    assert(asig_mixer_set_amp(&mixer, 1, 0, .5) == ASIG_OK);
    assert(asig_panner_set_pan(&panner, .1, NULL) == ASIG_OK);
    assert(asig_s_panner_set_pan(&s_panner, .1, NULL) == ASIG_OK);
    asig_pan pan;
    asig_s_pan s_pan;
    asig_switch view;
    asig_mixer_voice mixer_voice;
    assert(asig_pan_init(&pan, &panner, 0, NULL) == ASIG_OK);
    assert(asig_s_pan_init(&s_pan, &s_panner, 0, NULL) == ASIG_OK);
    assert(asig_switch_init(&view, &switcher, 0, NULL) == ASIG_OK);
    assert(asig_mixer_voice_init(&mixer_voice, &mixer, 0, NULL) == ASIG_OK);
    const asig_stream *sources[] = {&pan.output.base.stream, &s_pan.output.base.stream};
    asig_selector selector;
    asig_voice_manager manager;
    assert(asig_selector_init_from_server(&selector, &server, sources, 2, NULL) == ASIG_OK);
    assert(asig_selector_set_voice(&selector, .5, NULL) == ASIG_OK);
    assert(asig_voice_manager_init_from_server(&manager, &server, &input, sources, 2, NULL) == ASIG_OK);
    asig_stream *streams[] = {
        &panner.base.stream, &s_panner.base.stream, &switcher.base.stream, &mixer.base.stream,
        &pan.output.base.stream, &s_pan.output.base.stream, &view.output.base.stream,
        &mixer_voice.output.base.stream, &selector.base.stream, &manager.base.stream
    };
    for (int i = 0; i < 10; i++)
    {
        assert(asig_server_add(&server, streams[i]) == ASIG_OK);
        asig_stream_start(streams[i], 0, 0, 0, 0);
    }

    float output[14];
    for (int i = 0; i < 3; i++)
    {
        asig_server_process(&server, output, NULL, NULL);
        assert(isfinite(selector.base.data[0]));
        assert(selector.base.data[0] > 0);
        assert(mixer_voice.output.base.data[0] > 0);
    }

    asig_voice_manager_destroy(&manager);
    asig_selector_destroy(&selector);
    asig_mixer_voice_destroy(&mixer_voice);
    asig_switch_destroy(&view);
    asig_s_pan_destroy(&s_pan);
    asig_pan_destroy(&pan);
    asig_mixer_destroy(&mixer);
    asig_switcher_destroy(&switcher);
    asig_s_panner_destroy(&s_panner);
    asig_panner_destroy(&panner);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);

    return 0;
}
