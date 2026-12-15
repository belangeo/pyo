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

/* Envelope attack reaches unity, sustain is correct, and a finite duration returns to silence. */
int main(void)
{
    asig_adsr self;
    assert(asig_adsr_init(&self, 8000, 1, NULL) == ASIG_OK);
    asig_adsr_set_attack(&self, .001);
    asig_adsr_set_decay(&self, .001);
    asig_adsr_set_sustain(&self, .5);
    asig_adsr_set_release(&self, .001);
    asig_adsr_set_dur(&self, .005);
    asig_adsr_play(&self);
    for (int sample = 0; sample < 64; sample++)
    {
        asig_adsr_process(&self);
        assert(self.base.data[0] >= 0 && self.base.data[0] <= 1.00001);
        if (sample == 8)
        {
            test_close(self.base.data[0], 1);
        }

        if (sample == 20)
        {
            test_close(self.base.data[0], .5);
        }
    }

    test_close(self.base.data[0], 0);
    asig_adsr_destroy(&self);

    return 0;
}
