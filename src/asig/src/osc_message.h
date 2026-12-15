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

/** @file osc_message.h
 * @brief Owned prepared typed OSC messages.
 */
#ifndef ASIG_OSC_MESSAGE_H
#define ASIG_OSC_MESSAGE_H

#include "osc_value.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Prepares typed values for transmission as an OSC message.
 *
 * Owned prepared OSC message; keep storage stable and destroy before reinitializing it.
 */
typedef struct
{
    void *handle; /**< Private owned liblo message and copied argument storage. */
} asig_osc_message;

/**
 * @brief Initialize an empty prepared message using liblo-owned storage.
 * @param self Uninitialized or destroyed storage; failure is safe to destroy.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_osc_message_init(asig_osc_message *self);

/**
 * @brief Prepare a complete replacement message atomically, copying all argument payloads.
 * @param self Initialized message.
 * @param values Borrowed count-element array; string/blob owners need remain alive only through this call. Characters must be ASCII and blobs fit INT32_MAX bytes.
 * @param count Number of values, including boolean/nil tags; zero permits values to be NULL.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY; failure preserves the previous message. Liblo may allocate.
 */
asig_status asig_osc_message_set(asig_osc_message *self, const asig_osc_value *values, size_t count);

/**
 * @brief Read the prepared tag sequence without a leading comma.
 * @param self Initialized message.
 * @return Borrowed NUL-terminated tags until replacement/destruction, or NULL for invalid storage.
 */
const char * asig_osc_message_get_types(const asig_osc_message *self);

/**
 * @brief Release prepared argument storage.
 * @param self Initialized, zeroed or destroyed storage; NULL and repeated calls are accepted.
 */
void asig_osc_message_destroy(asig_osc_message *self);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_OSC_MESSAGE_H
