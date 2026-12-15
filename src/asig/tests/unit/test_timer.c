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

/* Elapsed time between start and stop triggers is measured in seconds. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    signals.input[0] = 1;
    signals.control[8] = 1;
    asig_timer self;
    assert(asig_timer_init(&self, 8192, 16, NULL) == ASIG_OK);
    assert(asig_timer_set_input(&self, 0, &signals.parameter) == ASIG_OK);
    assert(asig_timer_set_input2(&self, 0, &signals.source) == ASIG_OK);
    asig_timer_process(&self);
    test_close(self.base.data[15], 8.0 / 8192);
    asig_timer_destroy(&self);

    return 0;
}
