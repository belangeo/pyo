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

/* Scalar and audio-rate values propagate exactly, followed by mul/add arithmetic. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    asig_sig self;
    assert(asig_sig_init(&self, 8000, 16, NULL) == ASIG_OK);
    assert(asig_sig_set_value(&self, .25, NULL) == ASIG_OK);
    asig_sig_process(&self);
    test_constant(self.base.data, 16, .25);
    for (int i = 0; i < 16; i++)
    {
        signals.control[i] = (asig_sample)i / 16;
    }

    assert(asig_sig_set_value(&self, 0, &signals.parameter) == ASIG_OK);
    asig_object_set_mul(&self.base, 2);
    asig_object_set_add(&self.base, -.5);
    asig_sig_process(&self);
    for (int i = 0; i < 16; i++)
    {
        test_close(self.base.data[i], i / 8.0 - .5);
    }

    asig_sig_destroy(&self);

    return 0;
}
