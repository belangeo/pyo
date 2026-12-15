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

/* Phase increments accumulate with the expected hop-dependent slope. */
int main(void)
{
    const int counts[] = {1, 3, 4, 16};
    for (int mode = 0; mode < 4; mode++)
    {
        int overlaps = counts[mode];
        asig_sample values[16][64];
        asig_stream streams[16];
        const asig_stream *inputs[16];
        for (int j = 0; j < overlaps; j++)
        {
            for (int i = 0; i < 64; i++)
            {
                values[j][i] = .125;
            }

            asig_stream_init(&streams[j], 64, values[j], NULL, NULL);
            inputs[j] = &streams[j];
        }

        asig_frame_accum self;
        assert(asig_frame_accum_init(&self, 8000, 64, inputs, 32, overlaps, NULL) == ASIG_OK);

        for (int block = 0; block < 5; block++)
        {
            asig_frame_accum_process(&self);
            for (int j = 0; j < overlaps; j++)
            {
                for (int i = 0; i < 64; i++)
                {
                    test_close(self.base.outputs[j].data[i], .125 * ((block * 64 + i) / (32 / overlaps) + 1));
                }
            }
        }

        asig_frame_accum_destroy(&self);
    }

    return 0;
}
