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
    asig_sig input;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 8, 2) == ASIG_OK);
    assert(asig_sig_init_from_server(&input, &server, NULL) == ASIG_OK);
    assert(asig_sig_set_value(&input, .5, NULL) == ASIG_OK);
    asig_sig_process(&input);

    /* Construct, render and destroy Print through installed public declarations. */
    asig_print print;
    assert(asig_print_init_from_server(&print, &server, NULL) == ASIG_OK);
    assert(asig_print_set_input(&print, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &print.base.stream) == ASIG_OK);
    asig_print_process(&print);
    assert(isfinite(print.base.data[7]));
    asig_print_destroy(&print);

    /* Construct, render and destroy Snap through installed public declarations. */
    asig_snap snap;
    assert(asig_snap_init_from_server(&snap, &server, NULL) == ASIG_OK);
    assert(asig_snap_set_input(&snap, 0, &input.base.stream) == ASIG_OK);
    const asig_sample pitches[] = {0, 4, 7};
    assert(asig_snap_set_choice(&snap, pitches, 3) == ASIG_OK);
    assert(asig_server_add(&server, &snap.base.stream) == ASIG_OK);
    asig_snap_process(&snap);
    assert(isfinite(snap.base.data[7]));
    asig_snap_destroy(&snap);

    /* Construct, render and destroy Interp through installed public declarations. */
    asig_interp interp;
    assert(asig_interp_init_from_server(&interp, &server, NULL) == ASIG_OK);
    assert(asig_interp_set_input(&interp, 0, &input.base.stream) == ASIG_OK);
    assert(asig_interp_set_input2(&interp, 0, &input.base.stream) == ASIG_OK);
    assert(asig_interp_set_interp(&interp, 0.5, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &interp.base.stream) == ASIG_OK);
    asig_interp_process(&interp);
    assert(isfinite(interp.base.data[7]));
    asig_interp_destroy(&interp);

    /* Construct, render and destroy SampHold through installed public declarations. */
    asig_samp_hold samp_hold;
    assert(asig_samp_hold_init_from_server(&samp_hold, &server, NULL) == ASIG_OK);
    assert(asig_samp_hold_set_input(&samp_hold, 0, &input.base.stream) == ASIG_OK);
    assert(asig_samp_hold_set_control(&samp_hold, 0, &input.base.stream) == ASIG_OK);
    assert(asig_samp_hold_set_value(&samp_hold, 0, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &samp_hold.base.stream) == ASIG_OK);
    asig_samp_hold_process(&samp_hold);
    assert(isfinite(samp_hold.base.data[7]));
    asig_samp_hold_destroy(&samp_hold);

    /* Construct, render and destroy TrackHold through installed public declarations. */
    asig_track_hold track_hold;
    assert(asig_track_hold_init_from_server(&track_hold, &server, NULL) == ASIG_OK);
    assert(asig_track_hold_set_input(&track_hold, 0, &input.base.stream) == ASIG_OK);
    assert(asig_track_hold_set_control(&track_hold, 0, &input.base.stream) == ASIG_OK);
    assert(asig_track_hold_set_value(&track_hold, 0, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &track_hold.base.stream) == ASIG_OK);
    asig_track_hold_process(&track_hold);
    assert(isfinite(track_hold.base.data[7]));
    asig_track_hold_destroy(&track_hold);

    /* Construct, render and destroy Compare through installed public declarations. */
    asig_compare compare;
    assert(asig_compare_init_from_server(&compare, &server, NULL) == ASIG_OK);
    assert(asig_compare_set_input(&compare, 0, &input.base.stream) == ASIG_OK);
    assert(asig_compare_set_comp(&compare, 0, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &compare.base.stream) == ASIG_OK);
    asig_compare_process(&compare);
    assert(isfinite(compare.base.data[7]));
    asig_compare_destroy(&compare);

    /* Construct, render and destroy Between through installed public declarations. */
    asig_between between;
    assert(asig_between_init_from_server(&between, &server, NULL) == ASIG_OK);
    assert(asig_between_set_input(&between, 0, &input.base.stream) == ASIG_OK);
    assert(asig_between_set_min(&between, 0, NULL) == ASIG_OK);
    assert(asig_between_set_max(&between, 1, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &between.base.stream) == ASIG_OK);
    asig_between_process(&between);
    assert(isfinite(between.base.data[7]));
    asig_between_destroy(&between);

    /* Construct, render and destroy Denorm through installed public declarations. */
    asig_denorm denorm;
    assert(asig_denorm_init_from_server(&denorm, &server, NULL) == ASIG_OK);
    assert(asig_denorm_set_input(&denorm, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &denorm.base.stream) == ASIG_OK);
    asig_denorm_process(&denorm);
    assert(isfinite(denorm.base.data[7]));
    asig_denorm_destroy(&denorm);

    /* Construct, render and destroy DBToA through installed public declarations. */
    asig_db_to_a db_to_a;
    assert(asig_db_to_a_init_from_server(&db_to_a, &server, NULL) == ASIG_OK);
    assert(asig_db_to_a_set_input(&db_to_a, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &db_to_a.base.stream) == ASIG_OK);
    asig_db_to_a_process(&db_to_a);
    assert(isfinite(db_to_a.base.data[7]));
    asig_db_to_a_destroy(&db_to_a);

    /* Construct, render and destroy AToDB through installed public declarations. */
    asig_a_to_db a_to_db;
    assert(asig_a_to_db_init_from_server(&a_to_db, &server, NULL) == ASIG_OK);
    assert(asig_a_to_db_set_input(&a_to_db, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &a_to_db.base.stream) == ASIG_OK);
    asig_a_to_db_process(&a_to_db);
    assert(isfinite(a_to_db.base.data[7]));
    asig_a_to_db_destroy(&a_to_db);

    /* Construct, render and destroy Scale through installed public declarations. */
    asig_scale scale;
    assert(asig_scale_init_from_server(&scale, &server, NULL) == ASIG_OK);
    assert(asig_scale_set_input(&scale, 0, &input.base.stream) == ASIG_OK);
    assert(asig_scale_set_in_min(&scale, 0, NULL) == ASIG_OK);
    assert(asig_scale_set_in_max(&scale, 1, NULL) == ASIG_OK);
    assert(asig_scale_set_out_min(&scale, 0, NULL) == ASIG_OK);
    assert(asig_scale_set_out_max(&scale, 1, NULL) == ASIG_OK);
    assert(asig_scale_set_exp(&scale, 1, NULL) == ASIG_OK);
    assert(asig_server_add(&server, &scale.base.stream) == ASIG_OK);
    asig_scale_process(&scale);
    assert(isfinite(scale.base.data[7]));
    asig_scale_destroy(&scale);

    /* Construct, render and destroy CentsToTranspo through installed public declarations. */
    asig_cents_to_transpo cents_to_transpo;
    assert(asig_cents_to_transpo_init_from_server(&cents_to_transpo, &server, NULL) == ASIG_OK);
    assert(asig_cents_to_transpo_set_input(&cents_to_transpo, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &cents_to_transpo.base.stream) == ASIG_OK);
    asig_cents_to_transpo_process(&cents_to_transpo);
    assert(isfinite(cents_to_transpo.base.data[7]));
    asig_cents_to_transpo_destroy(&cents_to_transpo);

    /* Construct, render and destroy TranspoToCents through installed public declarations. */
    asig_transpo_to_cents transpo_to_cents;
    assert(asig_transpo_to_cents_init_from_server(&transpo_to_cents, &server, NULL) == ASIG_OK);
    assert(asig_transpo_to_cents_set_input(&transpo_to_cents, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &transpo_to_cents.base.stream) == ASIG_OK);
    asig_transpo_to_cents_process(&transpo_to_cents);
    assert(isfinite(transpo_to_cents.base.data[7]));
    asig_transpo_to_cents_destroy(&transpo_to_cents);

    /* Construct, render and destroy MToF through installed public declarations. */
    asig_m_to_f m_to_f;
    assert(asig_m_to_f_init_from_server(&m_to_f, &server, NULL) == ASIG_OK);
    assert(asig_m_to_f_set_input(&m_to_f, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &m_to_f.base.stream) == ASIG_OK);
    asig_m_to_f_process(&m_to_f);
    assert(isfinite(m_to_f.base.data[7]));
    asig_m_to_f_destroy(&m_to_f);

    /* Construct, render and destroy FToM through installed public declarations. */
    asig_f_to_m f_to_m;
    assert(asig_f_to_m_init_from_server(&f_to_m, &server, NULL) == ASIG_OK);
    assert(asig_f_to_m_set_input(&f_to_m, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &f_to_m.base.stream) == ASIG_OK);
    asig_f_to_m_process(&f_to_m);
    assert(isfinite(f_to_m.base.data[7]));
    asig_f_to_m_destroy(&f_to_m);

    /* Construct, render and destroy MToT through installed public declarations. */
    asig_m_to_t m_to_t;
    assert(asig_m_to_t_init_from_server(&m_to_t, &server, NULL) == ASIG_OK);
    assert(asig_m_to_t_set_input(&m_to_t, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &m_to_t.base.stream) == ASIG_OK);
    asig_m_to_t_process(&m_to_t);
    assert(isfinite(m_to_t.base.data[7]));
    asig_m_to_t_destroy(&m_to_t);

    /* Construct, render and destroy Resample through installed public declarations. */
    asig_resample resample;
    assert(asig_resample_init_from_server(&resample, &server, 2, NULL) == ASIG_OK);
    assert(asig_resample_set_input(&resample, 0, &input.base.stream) == ASIG_OK);
    assert(asig_server_add(&server, &resample.base.stream) == ASIG_OK);
    asig_resample_process(&resample);
    assert(isfinite(resample.base.data[7]));
    asig_resample_destroy(&resample);

    asig_sig_destroy(&input);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);

    return 0;
}
