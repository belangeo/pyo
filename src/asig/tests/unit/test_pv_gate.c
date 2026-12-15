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

#include "test_support.h"

/* Known spectral bins obey mixing, gating, transposition or neutral-control expectations. */
int main(void)
{
    test_pv_frame input;
    test_pv_frame_init(&input, 1, 500);

    asig_pv_gate self;
    assert(asig_pv_gate_init(&self, 8000, 4, &input.stream, NULL) == ASIG_OK);
    assert(asig_pv_gate_set_thresh(&self, -20, NULL) == ASIG_OK);
    assert(asig_pv_gate_set_damp(&self, 0, NULL) == ASIG_OK);
    assert(asig_pv_gate_process(&self) == ASIG_OK);
    test_close(self.base.pv.magn[0][1], 1);
    test_close(self.base.pv.freq[0][1], 500);
    input.magnitude[1][1] = .01;
    assert(asig_pv_gate_process(&self) == ASIG_OK);
    test_close(self.base.pv.magn[1][1], 0);
    test_close(self.base.pv.freq[1][1], 500);
    for (int i = 0; i < 4; i++)
    {
        assert(self.base.pv.count[i] == input.count[i]);
    }

    asig_pv_gate_destroy(&self);

    return 0;
}
