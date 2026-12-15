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

int main(void)
{
    asig_server server;
    uint32_t state = 123;
    asig_sample choices[] = {1,2};
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,8000,7,2) == ASIG_OK);
    asig_randi randi;
    assert(asig_randi_init_from_server(&randi,&server, &state, NULL) == ASIG_OK);
    asig_randi_process(&randi);
    assert(randi.base.bufsize == 7);
    asig_randi_destroy(&randi);
    asig_randh randh;
    assert(asig_randh_init_from_server(&randh,&server, &state, NULL) == ASIG_OK);
    asig_randh_process(&randh);
    assert(randh.base.bufsize == 7);
    asig_randh_destroy(&randh);
    asig_choice choice;
    assert(asig_choice_init_from_server(&choice,&server, choices, 2, &state, NULL) == ASIG_OK);
    asig_choice_process(&choice);
    assert(choice.base.bufsize == 7);
    asig_choice_destroy(&choice);
    asig_rand_int rand_int;
    assert(asig_rand_int_init_from_server(&rand_int,&server, &state, NULL) == ASIG_OK);
    asig_rand_int_process(&rand_int);
    assert(rand_int.base.bufsize == 7);
    asig_rand_int_destroy(&rand_int);
    asig_rand_dur rand_dur;
    assert(asig_rand_dur_init_from_server(&rand_dur,&server, &state, NULL) == ASIG_OK);
    asig_rand_dur_process(&rand_dur);
    assert(rand_dur.base.bufsize == 7);
    asig_rand_dur_destroy(&rand_dur);
    asig_xnoise xnoise;
    assert(asig_xnoise_init_from_server(&xnoise,&server, &state, NULL) == ASIG_OK);
    asig_xnoise_process(&xnoise);
    assert(xnoise.base.bufsize == 7);
    asig_xnoise_destroy(&xnoise);
    asig_xnoise_midi xnoise_midi;
    assert(asig_xnoise_midi_init_from_server(&xnoise_midi,&server, &state, NULL) == ASIG_OK);
    asig_xnoise_midi_process(&xnoise_midi);
    assert(xnoise_midi.base.bufsize == 7);
    asig_xnoise_midi_destroy(&xnoise_midi);
    asig_xnoise_dur xnoise_dur;
    assert(asig_xnoise_dur_init_from_server(&xnoise_dur,&server, &state, NULL) == ASIG_OK);
    asig_xnoise_dur_process(&xnoise_dur);
    assert(xnoise_dur.base.bufsize == 7);
    asig_xnoise_dur_destroy(&xnoise_dur);
    asig_urn urn;
    assert(asig_urn_init_from_server(&urn,&server, 7, &state, NULL) == ASIG_OK);
    asig_urn_process(&urn);
    assert(urn.base.bufsize == 7);
    asig_urn_destroy(&urn);
    asig_logi_map logi_map;
    assert(asig_logi_map_init_from_server(&logi_map,&server, .5, NULL) == ASIG_OK);
    asig_logi_map_process(&logi_map);
    assert(logi_map.base.bufsize == 7);
    asig_logi_map_destroy(&logi_map);
    asig_server_destroy(&server);

    return 0;
}
