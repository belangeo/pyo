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

/* A matching MIDI message maps to the specified endpoint and channel filtering ignores other channels. */
int main(void)
{
    asig_midi_message event = {192 | (42L << 8) | (0L << 16), 0};
    asig_midi_input input = {&event, 1, 1, 0, 0, 1};
    asig_programin self;
    assert(asig_programin_init(&self, 8000, 16, &input, 1, NULL) == ASIG_OK);
    asig_programin_process(&self);
    test_constant(self.base.data, 16, 42);
    event.message = (192 | 1) | (0L << 8) | (0L << 16);
    asig_programin_process(&self);
    test_constant(self.base.data, 16, 42);
    asig_programin_destroy(&self);

    return 0;
}
