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

/* A selected hardware-input channel deinterleaves exactly into its mono output. */
int main(void)
{
    asig_sample interleaved[32];
    for (int i = 0; i < 16; i++)
    {
        interleaved[i * 2] = .25;
        interleaved[i * 2 + 1] = -.75;
    }

    asig_input_buffer buffer;
    assert(asig_input_buffer_set(&buffer, interleaved, 16, 2) == ASIG_OK);
    asig_input self;
    assert(asig_input_init(&self, 8000, 16, &buffer, 1, NULL) == ASIG_OK);
    asig_input_process(&self);
    test_constant(self.base.data, 16, -.75);
    asig_input_destroy(&self);

    return 0;
}
