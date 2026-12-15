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

/* A standard unit-conversion landmark has the documented result. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = 2;
    }

    asig_transpo_to_cents self;
    assert(asig_transpo_to_cents_init(&self, 8000, 16, NULL) == ASIG_OK);
    assert(asig_transpo_to_cents_set_input(&self, 0, &signals.source) == ASIG_OK);
    asig_transpo_to_cents_process(&self);
    test_constant(self.base.data, 16, 1200);
    asig_transpo_to_cents_destroy(&self);

    return 0;
}
