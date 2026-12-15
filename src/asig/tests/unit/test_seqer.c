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

/* The event clock produces discrete events; component views copy the selected plane without advancing it. */
int main(void)
{
    const double sequence[] = {1};
    asig_seqer self;
    assert(asig_seqer_init(&self, 8192, 1, 1, sequence, 1, NULL) == ASIG_OK);
    assert(asig_seqer_set_time(&self, 8.0 / 8192, NULL) == ASIG_OK);

    const asig_stream *raw = asig_seqer_get_output(&self, 0, 0);
    assert(raw);
    int events = 0;
    for (int sample = 0; sample < 128; sample++)
    {

        asig_seqer_process(&self);

        assert(raw->data[0] == 0 || raw->data[0] == 1);
        events += raw->data[0] == 1;
    }

    assert(events >= 12);
    asig_seqer_destroy(&self);

    return 0;
}
