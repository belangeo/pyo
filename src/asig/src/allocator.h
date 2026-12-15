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

/**
 * @file allocator.h
 * @brief Allocator customization and the standard C allocator.
 */

#ifndef ASIG_ALLOCATOR_H
#define ASIG_ALLOCATOR_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Memory allocation callbacks and host-owned allocator state.
 *
 * Supply all three callbacks when overriding allocation. They follow malloc/realloc/free semantics and
 * receive context unchanged. Native objects copy this descriptor, but do not copy, retain, or free context.
 * Keep context alive until all allocations using it have been released.
 */
typedef struct
{
    void *context; /**< Borrowed allocator state; NULL is valid if callbacks accept it. */

    /**
     * @brief Allocate a block of memory.
     *
     * @param[in] context Host allocator state.
     * @param[in] bytes Requested allocation size in bytes.
     *
     * @return A suitably aligned block of at least bytes bytes, or NULL on failure.
     */
    void *(*alloc)(void *context, size_t bytes);

    /**
     * @brief Resize a previously allocated block.
     *
     * On failure the original block must remain valid. Successful reallocation may move it; its existing
     * contents are preserved up to the smaller size.
     *
     * @param[in] context Host allocator state.
     * @param[in,out] pointer Allocation returned by these callbacks, or NULL to allocate a new block.
     * @param[in] bytes Requested new size in bytes.
     *
     * @return The resized allocation, or NULL on allocation failure.
     */
    void *(*realloc)(void *context, void *pointer, size_t bytes);

    /**
     * @brief Release an allocation made by this allocator.
     *
     * @param[in] context Host allocator state.
     * @param[in,out] pointer Allocation to release; NULL must be accepted.
     */
    void (*free)(void *context, void *pointer);
} asig_allocator;

/**
 * @brief Check that an allocator supplies all required callbacks.
 *
 * Does not allocate memory or invoke callbacks. A NULL context is valid. Callback behavior and
 * context lifetime remain the caller's responsibility.
 *
 * @param allocator Allocator descriptor to inspect, or NULL.
 * @retval 1 The descriptor supplies alloc, realloc, and free callbacks.
 * @retval 0 The descriptor is NULL or a required callback is missing.
 */
int asig_allocator_is_valid(const asig_allocator *allocator);

/**
 * @brief Get an allocator backed by the C standard library.
 *
 * The returned callbacks use malloc(), realloc(), and free(). They ignore the context, which is NULL.
 * Calling this function does not allocate memory.
 *
 * @return An allocator value that can be passed to native initialization functions or copied into host
 *     state.
 */
asig_allocator asig_default_allocator(void);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_ALLOCATOR_H
