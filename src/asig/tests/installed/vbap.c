/*
 * SPDX-License-Identifier: ISC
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
    asig_vbap layout, copy;
    const float azimuth[] = {-135, -90, -45, 0, 45, 90, 135, 180};
    assert(asig_vbap_init(&layout, 2, 8, azimuth, NULL, NULL, 0, NULL) == ASIG_OK);
    asig_vbap_compute_spans(&layout, 40, 0, .2, 0);
    assert(asig_vbap_clone(&copy, &layout, NULL) == ASIG_OK);
    int triplets[8][3];
    assert(asig_vbap_get_triplets(&copy, triplets, 8) == ASIG_OK);
    for (int i = 0; i < 8; i++)
    {
        assert(isfinite(copy.gains[i]) && copy.gains[i] >= 0);
    }

    asig_vbap_destroy(&layout);
    asig_vbap_destroy(&copy);
    asig_binaural_panner fixed;
    asig_binaural_panner_init(&fixed);
    asig_binaural_panner_compute(&fixed, 30, 20, .4, .2);
    asig_vbap_compute_spans(&fixed, -40, 10, .3, .1);
    assert(fixed.ls_am == 16 && fixed.ls_set_am == 8);
    asig_vbap_destroy(&fixed);
    asig_server server;
    asig_sig signal;
    assert(asig_server_init(&server, NULL) == ASIG_OK);
    assert(asig_server_configure(&server, 8000, 8, 2) == ASIG_OK);
    assert(asig_sig_init_from_server(&signal, &server, NULL) == ASIG_OK);
    assert(asig_sig_set_value(&signal, .3, NULL) == ASIG_OK);
    asig_object_set_mul(&signal.base, 2);
    asig_sig_process(&signal);
    assert(fabs(signal.base.data[0] - .6) < 1e-6);
    asig_sig_destroy(&signal);
    asig_server_destroy(&server);

    return 0;
}
