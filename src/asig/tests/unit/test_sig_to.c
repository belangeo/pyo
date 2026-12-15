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

/* A portamento is monotone, reaches the target and then holds it. */
int main(void)
{
    asig_sig_to self;
    assert(asig_sig_to_init(&self, 8000, 1, 0, NULL) == ASIG_OK);
    assert(asig_sig_to_set_time(&self, 0.002, NULL) == ASIG_OK);
    assert(asig_sig_to_set_value(&self, 1, NULL) == ASIG_OK);
    double previous = 0;
    for (int i = 0; i < 64; i++)
    {
        asig_sig_to_process(&self);
        double value = self.base.data[0];
        assert(value >= previous - 1e-6 && value <= 1.00001);
        previous = value;
    }

    test_close(previous, 1);
    asig_sig_to_destroy(&self);

    return 0;
}
