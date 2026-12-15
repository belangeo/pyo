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

/* Recording stores the input samples at their requested positions without touching a trailing canary. */
int main(void)
{
    test_signals signals;
    test_signals_init(&signals, 8);
    for (int i = 0; i < 8; i++)
    {
        signals.input[i] = i + 1;
        signals.control[i] = i;
    }

    asig_sample values[10] = {0};
    values[9] = 12345;
    asig_table table;
    asig_table_init(&table, values, 8, 8000);
    asig_table_write self;
    assert(asig_table_write_init(&self, 8000, 8, &table, &signals.source, &signals.parameter, NULL) == ASIG_OK);
    asig_table_write_set_mode(&self, 1);
    asig_table_write_play(&self);
    asig_table_write_process(&self);
    for (int i = 0; i < 8; i++)
    {
        test_close(values[i], i + 1);
    }

    test_close(values[9], 12345);
    asig_table_write_destroy(&self);

    return 0;
}
