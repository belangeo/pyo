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

/* Request POSIX mapping and file-size interfaces. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif // _POSIX_C_SOURCE

#include "shared_table.h"

#include <string.h>

#if !defined(_WIN32) && !defined(_WIN64)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif // !defined(_WIN32) && !defined(_WIN64)

asig_status asig_shared_table_init(
    asig_shared_table *self,
    const char *name,
    int create,
    size_t size,
    double sampling_rate,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !asig_table_size_is_valid(size) ||
        !asig_sample_rate_is_valid(sampling_rate) || !name || !name[0])
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->storage.allocator = selected;
#if !defined(_WIN32) && !defined(_WIN64)
    size_t bytes = (size + 1) * sizeof(asig_sample);
    off_t length = (off_t)bytes;
    if (length <= 0 || (uintmax_t)length != bytes)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->name = selected.alloc(selected.context, strlen(name) + 1);
    if (!self->name)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    strcpy(self->name, name);
    int descriptor = shm_open(name, create ? O_CREAT | O_RDWR : O_RDWR, S_IRUSR | S_IWUSR);
    if (descriptor < 0)
    {
        asig_shared_table_destroy(self);

        return ASIG_IO_ERROR;
    }

    self->create = create != 0;
    struct stat metadata;
    if ((create && ftruncate(descriptor, length) != 0) ||
        fstat(descriptor, &metadata) != 0 || metadata.st_size < length)
    {
        close(descriptor);
        asig_shared_table_destroy(self);

        return ASIG_IO_ERROR;
    }

    void *mapping = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    close(descriptor);
    if (mapping == MAP_FAILED)
    {
        asig_shared_table_destroy(self);

        return ASIG_IO_ERROR;
    }

    self->storage.table.data = mapping;
    self->storage.table.size = size;
    self->storage.table.sampling_rate = sampling_rate;
    if (create)
    {
        memset(mapping, 0, bytes);
    }

    return ASIG_OK;
#else
    (void)create;

    return ASIG_UNSUPPORTED_FORMAT;
#endif // !defined(_WIN32) && !defined(_WIN64)
}

void asig_shared_table_destroy(asig_shared_table *self)
{
    if (!self)
    {
        return;
    }

#if !defined(_WIN32) && !defined(_WIN64)
    if (self->storage.table.data)
    {
        munmap(self->storage.table.data, (self->storage.table.size + 1) * sizeof(asig_sample));
    }

    if (self->create && self->name)
    {
        shm_unlink(self->name);
    }

#endif // !defined(_WIN32) && !defined(_WIN64)

    if (self->name)
    {
        self->storage.allocator.free(self->storage.allocator.context, self->name);
    }

    memset(self, 0, sizeof(*self));
}
