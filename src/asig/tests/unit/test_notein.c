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

/* A note-on publishes pitch, normalized velocity and one sample-accurate note-on event. */
int main(void)
{
    asig_midi_message event = {0x90 | (60L << 8) | (127L << 16), 0};
    asig_midi_input input = {&event, 1, 1, 0, 0, 1};
    asig_midi_note producer;
    assert(asig_midi_note_init(&producer, 8000, 16, &input, 1, 0, 0, 127, 1, NULL) == ASIG_OK);
    asig_notein self;
    assert(asig_notein_init(&self, 8000, 16, &producer, 0, 0, NULL) == ASIG_OK);
    asig_midi_note_process(&producer);
    asig_notein_process(&self);
    test_constant(self.base.data, 16, 60);
    asig_notein_destroy(&self);
    asig_midi_note_destroy(&producer);

    return 0;
}
