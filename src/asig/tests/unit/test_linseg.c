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

/* An envelope reaches each declared breakpoint and holds the final value. */
int main(void)
{
    const double times[] = {0, .002, .004};
    const double targets[] = {.25, .75, .5};
    asig_linseg self;
    assert(asig_linseg_init(&self, 8000, 1, times, targets, 3, 0, 1, NULL) == ASIG_OK);
    asig_linseg_play(&self);
    for (int sample = 0; sample < 48; sample++)
    {
        asig_linseg_process(&self);
        assert(self.base.data[0] >= .249 && self.base.data[0] <= .751);
        if (sample == 0)
        {
            test_close(self.base.data[0], .25);
        }

        if (sample == 16)
        {
            test_close(self.base.data[0], .75);
        }
    }

    test_close(self.base.data[0], .5);
    asig_linseg_destroy(&self);

    return 0;
}
