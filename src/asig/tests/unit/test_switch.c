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

/* Endpoint routing sends the signal to the selected output and leaves the other output silent. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = 1;
    }

    asig_switcher producer;
    assert(asig_switcher_init(&producer, 8000, 16, &signals.source, 2, NULL) == ASIG_OK);
    assert(asig_switcher_set_voice(&producer, 1, NULL) == ASIG_OK);
    asig_switch self;
    assert(asig_switch_init(&self, &producer, 1, NULL) == ASIG_OK);
    asig_switcher_process(&producer);
    asig_switch_process(&self);
    test_constant(self.output.base.data, 16, 1);
    asig_switch_destroy(&self);
    asig_switcher_destroy(&producer);

    return 0;
}
