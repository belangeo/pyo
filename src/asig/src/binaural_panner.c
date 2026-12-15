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

/* Gain equations derived from Ville Pulkki's VBAP implementation, updated by belangeo (2017). */
#include "binaural_panner.h"

#include <math.h>
#include <string.h>

/* Inverse matrices prepared from the fixed sixteen-speaker binaural layout. */
static const asig_binaural_triplet initial_triplets[8] = {
    {{9, 10, 15}, {0.878813148, -1.22070301, -0.215184852, 0.530828834, 1.22070301, 0.215184852, -0.821050525, 0, 1.01543462}, {0, 0, 0}, 0, 0},
    {{9, 13, 14}, {0.704820991, 1.22070301, 1.7433753, -0.704820991, 1.22070301, 1.7433753, 0, -2.44140601, -1.7433753}, {0, 0, 0}, 0, 0},
    {{9, 13, 15}, {0.70482105, -1.6208185, -0.285716981, -0.70482105, -1.6208185, -0.285716981, 0, 1.88810205, 1.34826827}, {0, 0, 0}, 0, 0},
    {{10, 11, 12}, {0.704820991, -1.22070301, 1.7433753, 0, 2.44140601, -1.7433753, -0.704820991, -1.22070301, 1.7433753}, {0, 0, 0}, 0, 0},
    {{10, 12, 16}, {0.70482105, 1.6208185, -0.285716981, -0.70482105, 1.6208185, -0.285716981, 0, -1.88810205, 1.34826827}, {0, 0, 0}, 0, 0},
    {{10, 13, 15}, {-2.15032315, 4.94491959, 0.87168771, -3.55996537, 4.94491959, 0.87168771, 3.32597589, -5.7603693, 0}, {0, 0, 0}, 0, 0},
    {{10, 13, 16}, {3.55996466, -4.94491863, 0.871687531, 2.15032268, -4.94491863, 0.871687531, -3.32597518, 5.76036787, 0}, {0, 0, 0}, 0, 0},
    {{12, 13, 16}, {-0.878813148, 1.22070301, -0.215184852, -0.530828834, -1.22070301, 0.215184852, 0.821050525, 0, 1.01543462}, {0, 0, 0}, 0, 0},
};

void asig_binaural_panner_init(asig_binaural_panner *self)
{
    /* Eight inline sets keep this fixed-layout initializer allocation-free. */
    (void)asig_vbap_init_prepared(self, 3, 16, initial_triplets, 8, NULL);
}

void asig_binaural_panner_compute(
    asig_binaural_panner *self,
    float azimuth,
    float elevation,
    float azimuth_span,
    float elevation_span
)
{
    asig_vbap_compute_spans(self, azimuth, elevation, azimuth_span, elevation_span);
}
