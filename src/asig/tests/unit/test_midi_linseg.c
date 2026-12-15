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

/* A sustained MIDI gate reaches its sustain level and note-off returns the envelope to silence. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 1);
    const asig_sample times[] = {0, .001, .002};
    const asig_sample targets[] = {0, .5, 0};
    asig_midi_linseg self;
    assert(asig_midi_linseg_init(&self, 8000, 1, &signals.source, times, targets, 3, 1, NULL) == ASIG_OK);
    signals.input[0] = 1;
    for (int sample = 0; sample < 80; sample++)
    {
        asig_midi_linseg_process(&self);
    }

    test_close(self.base.data[0], .5);
    signals.input[0] = 0;
    for (int sample = 0; sample < 80; sample++)
    {
        asig_midi_linseg_process(&self);
    }

    test_close(self.base.data[0], 0);
    asig_midi_linseg_destroy(&self);

    return 0;
}
