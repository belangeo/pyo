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

/* The utility obeys its documented comparison, conversion or interpolation landmark. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = 3.9;
        signals.control[i] = .75;
    }

    asig_snap self;
    assert(asig_snap_init(&self, 8000, 16, NULL) == ASIG_OK);
    assert(asig_snap_set_input(&self, 0, &signals.source) == ASIG_OK);
    const asig_sample notes[] = {0, 4, 7};
    assert(asig_snap_set_choice(&self, notes, 3) == ASIG_OK);
    assert(asig_snap_set_scale(&self, 0) == ASIG_OK);
    asig_snap_process(&self);
    test_constant(self.base.data, 16, 4);
    asig_snap_destroy(&self);

    return 0;
}
