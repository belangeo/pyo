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

#ifndef ASIG_SF_MARKER_INTERNAL_H
#define ASIG_SF_MARKER_INTERNAL_H

#include "soundfile.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Distribution and rate arithmetic follows the configured sample precision. */
#ifdef ASIG_USE_DOUBLE
#define MARKER_LOG log
#define MARKER_POW pow
#define MARKER_TAN tan
#define MARKER_FABS fabs
#else
#define MARKER_LOG logf
#define MARKER_POW powf
#define MARKER_TAN tanf
#define MARKER_FABS fabsf
#endif // ASIG_USE_DOUBLE

/* Compute a safe stack-free equivalent of the original read-window length. */
static inline asig_status marker_length(
    int frames,
    int channels,
    asig_sample speed,
    asig_sample ratio,
    int64_t *length
)
{
    asig_sample delta = MARKER_FABS(speed)*ratio;
    double scaled = (asig_sample)(frames*delta)+0.5;
    if (!isfinite(speed) || !isfinite(scaled) || scaled < 0 || scaled > INT_MAX-65 || channels <= 0)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int64_t needed = (int64_t)scaled+64;
    if (needed > INT_MAX/channels || (size_t)needed+1 > SIZE_MAX/(size_t)channels/3/sizeof(asig_sample))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    *length = needed;

    return ASIG_OK;
}

/* Preserve a virtual cursor so reverse seam padding before frame zero is defined. */
static inline asig_status marker_seek(asig_soundfile *file, int64_t position, int64_t *cursor)
{
    *cursor = position;

    return position < 0 ? ASIG_OK : asig_soundfile_seek(file,position,SEEK_SET,NULL);
}

/* Zero unavailable leading/trailing frames; disk backends may allocate or block internally. */
static inline asig_status marker_read(asig_soundfile *file, int64_t *cursor, asig_sample *data, int64_t items)
{
    if (items < 0 || items%file->info.channels)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    memset(data,0,(size_t)items*sizeof(*data));
    size_t frames = (size_t)(items/file->info.channels);
    if (*cursor < 0)
    {
        uint64_t before = (uint64_t)(-(*cursor+1))+1;
        size_t leading = before > frames ? frames : (size_t)before;
        *cursor += (int64_t)leading;
        frames -= leading;
        data += leading*(size_t)file->info.channels;
        if (!frames)
        {
            return ASIG_OK;
        }

        asig_status status = asig_soundfile_seek(file,0,SEEK_SET,NULL);
        if (status != ASIG_OK)
        {
            return status;
        }
    }

    size_t actual = 0;
#ifdef ASIG_USE_DOUBLE
    asig_status status = asig_soundfile_read_double(file,data,frames,&actual);
#else
    asig_status status = asig_soundfile_read_float(file,data,frames,&actual);
#endif // ASIG_USE_DOUBLE
    *cursor += (int64_t)actual;

    return status;
}

/* Import positive intervals, discarding duplicate/boundary cues and supplying a whole-file fallback. */
static inline asig_status marker_import(
    asig_soundfile *file,
    const asig_allocator *allocator,
    asig_sample **markers,
    int *segments
)
{
    size_t count = 0;
    asig_status status = asig_soundfile_get_cues(file,NULL,0,&count);
    if (status != ASIG_OK)
    {
        return status;
    }

    if (count > INT_MAX-2 || count > SIZE_MAX/sizeof(uint64_t) || count > SIZE_MAX/sizeof(asig_sample)-2)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    uint64_t *offsets = count ? allocator->alloc(allocator->context,count*sizeof(*offsets)) : NULL;
    if (count && !offsets)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    if (count)
    {
        status = asig_soundfile_get_cues(file,offsets,count,&count);
    }

    asig_sample *prepared = status == ASIG_OK ? allocator->alloc(allocator->context,(count+2)*sizeof(*prepared)) : NULL;
    if (!prepared)
    {
        allocator->free(allocator->context,offsets);
        return status == ASIG_OK ? ASIG_OUT_OF_MEMORY : status;
    }

    size_t used = 1;
    prepared[0] = 0;
    uint64_t previous = 0;
    for (size_t i = 0; i < count; i++)
    {
        if (offsets[i] < previous || offsets[i] > (uint64_t)file->info.frames)
        {
            status = ASIG_INVALID_ARGUMENT;
            break;
        }

        previous = offsets[i];
        asig_sample converted = (asig_sample)offsets[i];
        if (offsets[i] == 0 || offsets[i] == (uint64_t)file->info.frames || converted == prepared[used-1])
        {
            continue;
        }

        prepared[used++] = converted;
    }

    allocator->free(allocator->context,offsets);
    asig_sample end = (asig_sample)file->info.frames;
    if (status != ASIG_OK || end <= prepared[used-1])
    {
        allocator->free(allocator->context,prepared);
        return ASIG_INVALID_ARGUMENT;
    }

    prepared[used] = end;
    *markers = prepared;
    *segments = (int)used;

    return ASIG_OK;
}

#endif // ASIG_SF_MARKER_INTERNAL_H
