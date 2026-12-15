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

/* Updates occur only on exact trigger samples, then hold a value in the configured domain. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 16);
    for (int i = 0; i < 16; i++)
    {
        signals.input[i] = i % 4 == 0 ? 1 : 0;
    }

    asig_trig_xnoise_midi self;
    assert(asig_trig_xnoise_midi_init(&self, 8000, 16, NULL) == ASIG_OK);
    assert(asig_trig_xnoise_midi_set_input(&self, 0, &signals.source) == ASIG_OK);
    uint32_t seed = 12345;
    asig_trig_xnoise_midi_set_random_state(&self, &seed);
    assert(asig_trig_xnoise_midi_set_type(&self, 0) == ASIG_OK);
    assert(asig_trig_xnoise_midi_set_mapping(&self, 0, 60, 72) == ASIG_OK);
    for (int block = 0; block < 16; block++)
    {
        asig_trig_xnoise_midi_process(&self);
        for (int i = 0; i < 16; i++)
        {
            double value = self.base.data[i];
            assert(value >= 60 && value <= 72 && value == floor(value));
            if (i % 4 != 0)
            {
                test_close(value, self.base.data[i - 1]);
            }
        }
    }

    asig_trig_xnoise_midi_destroy(&self);

    return 0;
}
