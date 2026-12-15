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

/* A triggered envelope advances monotonically through its two breakpoints and holds the final target. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 1);
    const asig_sample times[] = {0, 8.0 / 8192};
    const asig_sample targets[] = {0, 1};
    asig_trig_expseg self;
    assert(asig_trig_expseg_init(&self, 8192, 1, NULL) == ASIG_OK);
    assert(asig_trig_expseg_set_input(&self, 0, &signals.source) == ASIG_OK);
    assert(asig_trig_expseg_set_points(&self, times, targets, 2) == ASIG_OK);
    double previous = 0;
    int completions = 0;
    for (int sample = 0; sample < 32; sample++)
    {
        signals.input[0] = sample == 0 ? 1 : 0;
        asig_trig_expseg_process(&self);
        double value = self.base.data[0];
        completions += self.trigs_buffer[0] == 1;
        assert(value >= previous - 1e-6 && value <= 1.00001);
        previous = value;
    }

    test_close(previous, 1);
    assert(completions == 1);
    asig_trig_expseg_destroy(&self);

    return 0;
}
