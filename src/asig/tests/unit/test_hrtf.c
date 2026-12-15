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

/* An identical unit impulse at every measured direction preserves both ears after latency. */
int main(void)
{
    size_t directions = 0;
    for (int row = 0; row < 14; row++)
    {
        directions += asig_hrtf_data_row_count(row);
    }

    asig_sample *impulses = calloc(directions * 8, sizeof(*impulses));
    assert(impulses);
    for (size_t direction = 0; direction < directions; direction++)
    {
        impulses[direction * 8] = 1;
    }

    asig_hrtf_data data;
    assert(asig_hrtf_data_init(&data, 8, impulses, impulses, NULL) == ASIG_OK);
    free(impulses);
    test_signals signals;
    test_signals_init(&signals, 16);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = .25;
    }

    asig_hrtf self;
    assert(asig_hrtf_init(&self, 8000, 16, &signals.source, &data, NULL) == ASIG_OK);
    for (int block = 0; block < 32; block++)
    {
        asig_hrtf_process(&self);
    }

    test_constant(self.base.outputs[0].data, 16, .25);
    test_constant(self.base.outputs[1].data, 16, .25);
    asig_hrtf_destroy(&self);
    asig_hrtf_data_destroy(&data);

    return 0;
}
