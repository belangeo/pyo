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

/* Timestamped playback updates at declared offsets and silences after its final event. */
int main(void)
{
    const asig_sample values[] = {60, 64, 67};
    const int64_t times[] = {0, 4, 8};
    asig_notein_read self;
    assert(asig_notein_read_init(&self, 8000, 16, values, 3, times, 3, 0, NULL) == ASIG_OK);
    asig_notein_read_process(&self);
    for (int i = 0; i < 16; i++)
    {
        test_close(self.base.data[i], i < 4 ? 60 : i < 8 ? 64 : i == 8 ? 67 : 0);
    }

    asig_notein_read_destroy(&self);

    return 0;
}
