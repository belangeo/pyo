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
    uint32_t seed = 12345;
    asig_beater producer;
    assert(asig_beater_init(&producer, 8192, 1, 1, 4, 100, 100, 100, &seed, NULL) == ASIG_OK);
    assert(asig_beater_set_time(&producer, 8.0 / 8192, NULL) == ASIG_OK);
    asig_beater_reset(&producer);
    asig_beat_end_stream self;
    assert(asig_beat_end_stream_init(&self, &producer, 0, NULL) == ASIG_OK);
    const asig_stream *raw = asig_beater_get_output(&producer, 4, 0);
    assert(raw);
    int events = 0;
    for (int sample = 0; sample < 128; sample++)
    {

        asig_beater_process(&producer);
        asig_beat_end_stream_process(&self);
        test_close(self.output.base.data[0], raw->data[0]);
        assert(raw->data[0] == 0 || raw->data[0] == 1);
        events += raw->data[0] == 1;
    }


    asig_beat_end_stream_destroy(&self);
    asig_beater_destroy(&producer);

    return 0;
}
