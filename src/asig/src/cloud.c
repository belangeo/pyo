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

#include "cloud.h"

asig_status asig_cloud_init(
    asig_cloud *self,
    const asig_clouder *producer,
    int channel,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    return asig_output_init(
        &self->output,
        producer ? producer->base.sr : 0,
        producer ? producer->base.bufsize : 0,
        asig_clouder_get_output(producer, 0, channel),
        allocator
    );
}

void asig_cloud_process(asig_cloud *self)
{
    asig_output_process(&self->output);
}

void asig_cloud_destroy(asig_cloud *self)
{
    if (!self)
    {
        return;
    }

    asig_output_destroy(&self->output);
}
