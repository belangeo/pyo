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

/* Private socket/storage helpers; liblo types never enter public processor headers. */
#ifndef ASIG_OSC_NETWORK_INTERNAL_H
#define ASIG_OSC_NETWORK_INTERNAL_H

#include "allocator.h"
#include "server.h"

#include <lo/lo.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

/* Copy a NUL-terminated string with the caller's allocator. */
static inline char *osc_copy_string(const asig_allocator *allocator, const char *text)
{
    size_t bytes = strlen(text) + 1;
    char *copy = allocator->alloc(allocator->context, bytes);
    if (copy)
    {
        memcpy(copy, text, bytes);
    }

    return copy;
}

/* Validate exact paths and pattern strings before passing them to liblo. */
static inline int osc_valid_path(const char *path)
{
    return path && path[0] == '/';
}

#endif // ASIG_OSC_NETWORK_INTERNAL_H
