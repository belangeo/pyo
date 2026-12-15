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

/* A constant recorded spectrum is preserved after history fills, with no energy in other bins. */
int main(void)
{
    test_pv_frame input;
    test_pv_frame_init(&input, 1, 500);
    asig_sample delays[9] = {0};
    asig_sample feedback[9] = {0};
    asig_table delay_table, feedback_table;
    asig_table_init(&delay_table, delays, 8, 8000);
    asig_table_init(&feedback_table, feedback, 8, 8000);
    asig_pv_delay self;
    assert(asig_pv_delay_init(&self, 8000, 4, &input.stream, &delay_table, &feedback_table, .005, NULL) == ASIG_OK);
    for (int block = 0; block < 128; block++)
    {
        assert(asig_pv_delay_process(&self) == ASIG_OK);
    }

    for (int row = 0; row < 2; row++)
    {
        test_close(self.base.pv.magn[row][1], 1);
        test_close(self.base.pv.freq[row][1], 500);
        test_close(self.base.pv.magn[row][2], 0);
    }

    asig_pv_delay_destroy(&self);

    return 0;
}
