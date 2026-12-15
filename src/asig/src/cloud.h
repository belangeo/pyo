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

/** @file cloud.h
 * @brief Independent Cloud component view borrowing a stable producer block.
 */
#ifndef ASIG_CLOUD_H
#define ASIG_CLOUD_H

#include "output.h"
#include "clouder.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Generates random triggers.
 *
 * Generates random triggers with control over the generation density.
 *
 * A trigger is an audio signal with a value of 1 surrounded by 0s.
 *
 * The host starts the Cloud; initialization does not start it.
 *
 * Keep initialized storage stable and serialize edits, processing and destruction. Borrowed source and RNG
 * owners outlive their connections. Processing allocates nothing and calls no host callbacks.
 *
 * Independent Cloud component view borrowing a stable producer block.
 */
typedef struct asig_cloud
{
    asig_output output; /**< Owned native view, independent arithmetic and scheduling. */
} asig_cloud;

/**
 * @brief Initialize an inactive, unregistered component view without advancing its producer.
 * @param self Uninitialized or destroyed view storage; failure is safe to destroy.
 * @param producer Initialized producer; must remain alive until the view disconnects. Configuration is copied.
 * @param channel Voice index from zero through producer poly - 1.
 * @param allocator Callbacks to copy, or NULL for defaults; context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_OUT_OF_MEMORY; failure leaves storage safe to destroy.
 */
asig_status asig_cloud_init(
    asig_cloud *self,
    const asig_clouder *producer,
    int channel,
    const asig_allocator *allocator
);

/**
 * @brief Copy the component and apply independent arithmetic without allocation or producer advancement.
 * @param self Initialized view with a live producer; serialize all access.
 */
void asig_cloud_process(asig_cloud *self);

/**
 * @brief Unregister and release the view while leaving its producer unchanged.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_cloud_destroy(asig_cloud *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_CLOUD_H
