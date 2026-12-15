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
    asig_server server;
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,8000,7,2) == ASIG_OK);
    asig_pv_object input, second;
    assert(asig_pv_object_init(&input,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    assert(asig_pv_object_init(&second,8000,7,32,4,NULL,NULL,NULL) == ASIG_OK);
    for (int row = 0; row < 4; row++)
    {
        for (int k = 0; k < 16; k++)
        {
            input.pv.magn[row][k] = second.pv.magn[row][k] = .01;
            input.pv.freq[row][k] = second.pv.freq[row][k] = (asig_sample)(k*250);
        }
    }

    for (int i = 0; i < 7; i++)
    {
        input.pv.count[i] = second.pv.count[i] = 31;
    }

    asig_sample controls[18];
    for (int i = 0; i < 18; i++)
    {
        controls[i] = .3;
    }

    asig_table table = {controls,17,8000,0,0};
    asig_stream index;
    asig_stream_init(&index,7,controls,NULL,NULL);
    uint32_t random_state = 1;
    asig_pv_add_synth pv_add_synth;
    assert(asig_pv_add_synth_init_from_server(&pv_add_synth, &server, &input.pv, 5, 1, 2, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_add_synth.base.stream) == ASIG_OK);
    asig_stream_start(&pv_add_synth.base.stream,0,0,0,0);
    asig_pv_transpose pv_transpose;
    assert(asig_pv_transpose_init_from_server(&pv_transpose, &server, &input.pv, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_transpose.base.stream) == ASIG_OK);
    asig_stream_start(&pv_transpose.base.stream,0,0,0,0);
    asig_pv_gate pv_gate;
    assert(asig_pv_gate_init_from_server(&pv_gate, &server, &input.pv, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_gate.base.stream) == ASIG_OK);
    asig_stream_start(&pv_gate.base.stream,0,0,0,0);
    asig_pv_cross pv_cross;
    assert(asig_pv_cross_init_from_server(&pv_cross, &server, &input.pv, &second.pv, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_cross.base.stream) == ASIG_OK);
    asig_stream_start(&pv_cross.base.stream,0,0,0,0);
    asig_pv_mult pv_mult;
    assert(asig_pv_mult_init_from_server(&pv_mult, &server, &input.pv, &second.pv, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_mult.base.stream) == ASIG_OK);
    asig_stream_start(&pv_mult.base.stream,0,0,0,0);
    asig_pv_morph pv_morph;
    assert(asig_pv_morph_init_from_server(&pv_morph, &server, &input.pv, &second.pv, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_morph.base.stream) == ASIG_OK);
    asig_stream_start(&pv_morph.base.stream,0,0,0,0);
    asig_pv_filter pv_filter;
    assert(asig_pv_filter_init_from_server(&pv_filter, &server, &input.pv, &table, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_filter.base.stream) == ASIG_OK);
    asig_stream_start(&pv_filter.base.stream,0,0,0,0);
    asig_pv_delay pv_delay;
    assert(asig_pv_delay_init_from_server(&pv_delay, &server, &input.pv, &table, &table, .005, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_delay.base.stream) == ASIG_OK);
    asig_stream_start(&pv_delay.base.stream,0,0,0,0);
    asig_pv_buffer pv_buffer;
    assert(asig_pv_buffer_init_from_server(&pv_buffer, &server, &input.pv, &index, .005, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_buffer.base.stream) == ASIG_OK);
    asig_stream_start(&pv_buffer.base.stream,0,0,0,0);
    asig_pv_shift pv_shift;
    assert(asig_pv_shift_init_from_server(&pv_shift, &server, &input.pv, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_shift.base.stream) == ASIG_OK);
    asig_stream_start(&pv_shift.base.stream,0,0,0,0);
    asig_pv_amp_mod pv_amp_mod;
    assert(asig_pv_amp_mod_init_from_server(&pv_amp_mod, &server, &input.pv, 5, &random_state, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_amp_mod.base.stream) == ASIG_OK);
    asig_stream_start(&pv_amp_mod.base.stream,0,0,0,0);
    asig_pv_freq_mod pv_freq_mod;
    assert(asig_pv_freq_mod_init_from_server(&pv_freq_mod, &server, &input.pv, 5, &random_state, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_freq_mod.base.stream) == ASIG_OK);
    asig_stream_start(&pv_freq_mod.base.stream,0,0,0,0);
    asig_pv_buf_loops pv_buf_loops;
    assert(asig_pv_buf_loops_init_from_server(&pv_buf_loops, &server, &input.pv, .005, &random_state, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_buf_loops.base.stream) == ASIG_OK);
    asig_stream_start(&pv_buf_loops.base.stream,0,0,0,0);
    asig_pv_buf_tab_loops pv_buf_tab_loops;
    assert(asig_pv_buf_tab_loops_init_from_server(
        &pv_buf_tab_loops,
        &server,
        &input.pv,
        &table,
        .005,
        NULL
    ) == ASIG_OK);
    assert(asig_server_add(&server,&pv_buf_tab_loops.base.stream) == ASIG_OK);
    asig_stream_start(&pv_buf_tab_loops.base.stream,0,0,0,0);
    asig_pv_mix pv_mix;
    assert(asig_pv_mix_init_from_server(&pv_mix, &server, &input.pv, &second.pv, NULL) == ASIG_OK);
    assert(asig_server_add(&server,&pv_mix.base.stream) == ASIG_OK);
    asig_stream_start(&pv_mix.base.stream,0,0,0,0);
    float output[14];
    for (int block = 0; block < 12; block++)
    {
        asig_server_process(&server,output,NULL,NULL);
        assert(isfinite(pv_add_synth.base.data[0]));
        assert(pv_transpose.base.pv.valid && isfinite(pv_transpose.base.pv.magn[0][0]));
        assert(pv_gate.base.pv.valid && isfinite(pv_gate.base.pv.magn[0][0]));
        assert(pv_cross.base.pv.valid && isfinite(pv_cross.base.pv.magn[0][0]));
        assert(pv_mult.base.pv.valid && isfinite(pv_mult.base.pv.magn[0][0]));
        assert(pv_morph.base.pv.valid && isfinite(pv_morph.base.pv.magn[0][0]));
        assert(pv_filter.base.pv.valid && isfinite(pv_filter.base.pv.magn[0][0]));
        assert(pv_delay.base.pv.valid && isfinite(pv_delay.base.pv.magn[0][0]));
        assert(pv_buffer.base.pv.valid && isfinite(pv_buffer.base.pv.magn[0][0]));
        assert(pv_shift.base.pv.valid && isfinite(pv_shift.base.pv.magn[0][0]));
        assert(pv_amp_mod.base.pv.valid && isfinite(pv_amp_mod.base.pv.magn[0][0]));
        assert(pv_freq_mod.base.pv.valid && isfinite(pv_freq_mod.base.pv.magn[0][0]));
        assert(pv_buf_loops.base.pv.valid && isfinite(pv_buf_loops.base.pv.magn[0][0]));
        assert(pv_buf_tab_loops.base.pv.valid && isfinite(pv_buf_tab_loops.base.pv.magn[0][0]));
        assert(pv_mix.base.pv.valid && isfinite(pv_mix.base.pv.magn[0][0]));
    }

    asig_pv_mix_destroy(&pv_mix);
    asig_pv_buf_tab_loops_destroy(&pv_buf_tab_loops);
    asig_pv_buf_loops_destroy(&pv_buf_loops);
    asig_pv_freq_mod_destroy(&pv_freq_mod);
    asig_pv_amp_mod_destroy(&pv_amp_mod);
    asig_pv_shift_destroy(&pv_shift);
    asig_pv_buffer_destroy(&pv_buffer);
    asig_pv_delay_destroy(&pv_delay);
    asig_pv_filter_destroy(&pv_filter);
    asig_pv_morph_destroy(&pv_morph);
    asig_pv_mult_destroy(&pv_mult);
    asig_pv_cross_destroy(&pv_cross);
    asig_pv_gate_destroy(&pv_gate);
    asig_pv_transpose_destroy(&pv_transpose);
    asig_pv_add_synth_destroy(&pv_add_synth);
    assert(server.stream_count == 0);
    asig_pv_object_destroy(&input);
    asig_pv_object_destroy(&second);
    asig_server_destroy(&server);

    return 0;
}
