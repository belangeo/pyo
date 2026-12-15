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
 * @file fft_kernel.h
 * @brief Checked split-radix real Fourier transforms and twiddle preparation.
 */
#ifndef ASIG_FFT_KERNEL_H
#define ASIG_FFT_KERNEL_H

#include "types.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/**
 * @brief Check transform sizes against power-of-two, allocation, and signed-shift limits.
 * @param size Transform length in samples; supported powers of two start at two.
 * @retval 1 The size is supported without integer overflow in the kernels.
 * @retval 0 The size is unsupported or exceeds a limit.
 */
int asig_fft_size_is_valid(int size);

/**
 * @brief Fill split-radix trigonometric tables without allocating.
 * @param twiddle Four disjoint writable rows, each at least max(1, size / 8) samples.
 * @param size Supported transform size accepted by asig_fft_size_is_valid().
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT. Invalid arguments leave rows unchanged.
 */
asig_status asig_fft_compute_twiddle(asig_sample **twiddle, int size);

/**
 * @brief Compute a real forward transform normalized by the transform length.
 * @param data Writable input array of n samples; contents are destroyed.
 * @param outdata Writable array of n samples; may be data, but must not overlap twiddle rows.
 * @param n Supported transform length in samples.
 * @param twiddle Four prepared rows from asig_fft_compute_twiddle(), kept alive throughout the call.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT without changing arrays. Output packing is real bins
 *     zero through n/2, followed by imaginary bins n/2-1 through one in reverse order.
 */
asig_status asig_fft_forward(asig_sample *data, asig_sample *outdata, int n, asig_sample **twiddle);

/**
 * @brief Compute the unnormalized inverse of a packed real transform.
 * @param data Writable packed array of n samples in forward-output order; contents are destroyed.
 * @param outdata Writable array of n time-domain samples; may be data and must not overlap twiddle rows.
 * @param n Supported transform length in samples.
 * @param twiddle Four prepared rows from asig_fft_compute_twiddle(), kept alive throughout the call.
 * @return ASIG_OK, or ASIG_INVALID_ARGUMENT without changing arrays. A normalized forward/inverse
 *     pair reconstructs the input up to sample rounding.
 */
asig_status asig_fft_inverse(asig_sample *data, asig_sample *outdata, int n, asig_sample **twiddle);

#ifdef __cplusplus
}

#endif // __cplusplus

#endif // ASIG_FFT_KERNEL_H
