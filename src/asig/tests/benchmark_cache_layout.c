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

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include "asig.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Samples processed per block in every comparison. */
#define FRAMES 256

/* Paired timing samples used to compute each median ratio. */
#define TRIALS 7

/* Extra samples separating consecutive diagnostic state planes. */
#define PADDING 16

/* Number of fixed-size work batches per timing sample. */
static int timing_multiplier = 1;

/* Compare the original compact layout with the library's current allocation. */
static int packed_reference = 0;

/* Shared deterministic audio, control, table and envelope inputs. */
typedef struct
{
    asig_sample samples[65537];
    asig_sample envelope[1025];
    asig_sample input_samples[FRAMES];
    asig_sample input2_samples[FRAMES];
    asig_sample controls[FRAMES];
    asig_table table;
    asig_table env;
    asig_stream input;
    asig_stream input2;
    asig_stream control;
} fixture;

static void fixture_init(fixture *self)
{
    for (int i = 0; i <= 65536; i++)
    {
        self->samples[i] = sin(i * .07) * .6 + cos(i * .013) * .2;
    }

    for (int i = 0; i <= 1024; i++)
    {
        self->envelope[i] = .5 - .5 * cos(i * 6.283185307179586 / 1024);
    }

    for (int i = 0; i < FRAMES; i++)
    {
        self->input_samples[i] = .2 + sin(i * .07) * .3;
        self->input2_samples[i] = .1 + cos(i * .17) * .3;
        self->controls[i] = 1;
    }

    asig_table_init(&self->table, self->samples, 65536, 48000);
    asig_table_init(&self->env, self->envelope, 1024, 48000);
    asig_stream_init(&self->input, FRAMES, self->input_samples, NULL, NULL);
    asig_stream_init(&self->input2, FRAMES, self->input2_samples, NULL, NULL);
    asig_stream_init(&self->control, FRAMES, self->controls, NULL, NULL);
}

/* Count starting-line collisions for the measured CPU's 64-set, 64-byte L1 cache. */
static int peak_set_occupancy(asig_sample ***planes, int count)
{
    int occupancy[64] = {0};
    int peak = 0;
    for (int i = 0; i < count; i++)
    {
        int set = ((uintptr_t)*planes[i] / 64) % 64;
        occupancy[set]++;
        if (occupancy[set] > peak)
        {
            peak = occupancy[set];
        }
    }

    return peak;
}

/* Diagnostic-only layout edit: retain every sample while replacing physical plane spacing. */
static void repack(asig_sample **storage, asig_sample ***planes, const size_t *lengths, int count, size_t padding)
{
    size_t samples = 0;
    for (int i = 0; i < count; i++)
    {
        samples += lengths[i] + padding;
    }

    asig_sample *replacement = calloc(samples, sizeof(*replacement));
    assert(replacement);
    size_t offset = 0;
    for (int i = 0; i < count; i++)
    {
        memcpy(replacement + offset, *planes[i], lengths[i] * sizeof(*replacement));
        *planes[i] = replacement + offset;
        offset += lengths[i] + padding;
    }

    free(*storage);
    *storage = replacement;
}

static int compare_double(const void *left, const void *right)
{
    double first = *(const double *)left;
    double second = *(const double *)right;

    return first < second ? -1 : first > second;
}

static void check_output(const asig_sample *normal, const asig_sample *padded, size_t samples)
{
    assert(memcmp(normal, padded, samples * sizeof(*normal)) == 0);
    for (size_t i = 0; i < samples; i++)
    {
        assert(isfinite(normal[i]));
    }
}

/* Alternate timing order and verify bit-identical outputs after each matched batch. */
static void measure(
    const char *name,
    int parameter,
    int mode,
    int cost,
    asig_stream *normal,
    asig_stream *padded,
    const asig_sample *normal_output,
    const asig_sample *padded_output,
    size_t samples,
    int normal_peak,
    int padded_peak,
    uint32_t *normal_seed,
    uint32_t *padded_seed
)
{
    int blocks = 16384 / (cost > 0 ? cost : 1);
    if (blocks < 16)
    {
        blocks = 16;
    }
    else if (blocks > 4096)
    {
        blocks = 4096;
    }

    blocks *= timing_multiplier;
    for (int i = 0; i < 128; i++)
    {
        normal->process(normal->object);
        padded->process(padded->object);
    }

    check_output(normal_output, padded_output, samples);
    double ratios[TRIALS], normal_times[TRIALS], padded_times[TRIALS];
    for (int trial = 0; trial < TRIALS; trial++)
    {
        for (int step = 0; step < 2; step++)
        {
            int variant = (trial + step) % 2;
            asig_stream *stream = variant ? padded : normal;
            clock_t start = clock();
            for (int block = 0; block < blocks; block++)
            {
                stream->process(stream->object);
            }

            double seconds = (double)(clock() - start) / CLOCKS_PER_SEC;
            if (variant)
            {
                padded_times[trial] = seconds;
            }
            else
            {
                normal_times[trial] = seconds;
            }
        }

        check_output(normal_output, padded_output, samples);
        assert(!normal_seed || *normal_seed == *padded_seed);
        assert(normal_times[trial] > 0);
        ratios[trial] = padded_times[trial] / normal_times[trial];
    }

    printf("{\"object\":\"%s\",\"parameter\":%d,\"mode\":%d,\"blocks\":%d,", name, parameter, mode, blocks);
    printf("\"packed_reference\":%s,", packed_reference ? "true" : "false");
    printf("\"normal_peak_set\":%d,\"padded_peak_set\":%d,\"normal_seconds\":[", normal_peak, padded_peak);
    for (int i = 0; i < TRIALS; i++)
    {
        printf("%s%.6f", i ? "," : "", normal_times[i]);
    }

    printf("],\"padded_seconds\":[");
    for (int i = 0; i < TRIALS; i++)
    {
        printf("%s%.6f", i ? "," : "", padded_times[i]);
    }

    qsort(ratios, TRIALS, sizeof(*ratios), compare_double);
    printf(
        "],\"median_ratio\":%.6f,\"minimum_ratio\":%.6f,\"maximum_ratio\":%.6f,\"bit_identical\":true}\n",
        ratios[TRIALS / 2],
        ratios[0],
        ratios[TRIALS - 1]
    );
}

int main(int argc, char **argv)
{
    if (argc < 3 || argc > 6)
    {
        fprintf(
            stderr,
            "Usage: %s particle|granule|granulator|vocoder|bandsplit|oscbank|pvdelay|pvloops "
            "parameter [mode] [work_multiplier] [--packed-reference]\n",
            argv[0]
        );

        return 2;
    }

    char *end;
    long value = strtol(argv[2], &end, 10);
    if (*end || value <= 0 || value > 4096)
    {
        return 2;
    }

    int parameter = (int)value;
    int mode = 0;
    if (argc > 3)
    {
        long selected_mode = strtol(argv[3], &end, 10);
        if (*end || selected_mode < 0 || selected_mode > 1)
        {
            return 2;
        }

        mode = (int)selected_mode;
    }

    if (argc > 4)
    {
        long multiplier = strtol(argv[4], &end, 10);
        if (*end || multiplier < 1 || multiplier > 100)
        {
            return 2;
        }

        timing_multiplier = (int)multiplier;
    }

    if (mode && strcmp(argv[1], "bandsplit") && strcmp(argv[1], "oscbank") &&
        strcmp(argv[1], "pvdelay") && strcmp(argv[1], "pvloops"))
    {
        return 2;
    }

    if (argc > 5)
    {
        if (strcmp(argv[5], "--packed-reference") ||
            (strcmp(argv[1], "bandsplit") && strcmp(argv[1], "vocoder") && strcmp(argv[1], "granulator")))
        {
            return 2;
        }

        packed_reference = 1;
    }

    fixture inputs;
    fixture_init(&inputs);
    uint32_t normal_seed = 12345, padded_seed = 12345;
    if (!strcmp(argv[1], "particle"))
    {
        asig_particle normal, padded;
        assert(asig_particle_init(
            &normal,
            48000,
            FRAMES,
            &inputs.table,
            &inputs.env,
            parameter,
            &normal_seed,
            NULL
        ) == ASIG_OK);
        assert(asig_particle_init(
            &padded,
            48000,
            FRAMES,
            &inputs.table,
            &inputs.env,
            parameter,
            &padded_seed,
            NULL
        ) == ASIG_OK);
        asig_particle *objects[] = {&normal, &padded};
        for (int i = 0; i < 2; i++)
        {
            asig_particle *self = objects[i];
            assert(asig_particle_set_dens(self, 500, NULL) == ASIG_OK);
            assert(asig_particle_set_dur(self, .2, NULL) == ASIG_OK);
            assert(asig_particle_set_dev(self, .01, NULL) == ASIG_OK);
            assert(asig_particle_set_pos(self, 32768, NULL) == ASIG_OK);
        }

        asig_sample **planes[] = {&padded.gpos, &padded.glen, &padded.inc, &padded.phase, &padded.amp1, &padded.amp2};
        size_t lengths[] = {4096, 4096, 4096, 4096, 4096, 4096};
        int normal_peak = peak_set_occupancy(planes, 6);
        repack(&padded.storage, planes, lengths, 6, PADDING);
        measure(
            argv[1],
            parameter,
            mode,
            100,
            &normal.base.stream,
            &padded.base.stream,
            normal.base.samples,
            padded.base.samples,
            FRAMES * (size_t)parameter,
            normal_peak,
            peak_set_occupancy(planes, 6),
            &normal_seed,
            &padded_seed
        );
        asig_particle_destroy(&normal);
        asig_particle_destroy(&padded);
    }
    else if (!strcmp(argv[1], "granule"))
    {
        asig_granule normal, padded;
        assert(asig_granule_init(&normal, 48000, FRAMES, &inputs.table, &inputs.env, &normal_seed, NULL) == ASIG_OK);
        assert(asig_granule_init(&padded, 48000, FRAMES, &inputs.table, &inputs.env, &padded_seed, NULL) == ASIG_OK);
        asig_granule *objects[] = {&normal, &padded};
        for (int i = 0; i < 2; i++)
        {
            asig_granule *self = objects[i];
            assert(asig_granule_set_dens(self, parameter, NULL) == ASIG_OK);
            assert(asig_granule_set_dur(self, .2, NULL) == ASIG_OK);
            assert(asig_granule_set_pos(self, 32768, NULL) == ASIG_OK);
            asig_granule_set_sync(self, 1);
        }

        asig_sample **planes[] = {&padded.gpos, &padded.glen, &padded.inc, &padded.phase};
        size_t lengths[] = {4096, 4096, 4096, 4096};
        int normal_peak = peak_set_occupancy(planes, 4);
        repack(&padded.storage, planes, lengths, 4, PADDING);
        measure(
            argv[1],
            parameter,
            mode,
            parameter / 5,
            &normal.base.stream,
            &padded.base.stream,
            normal.base.data,
            padded.base.data,
            FRAMES,
            normal_peak,
            peak_set_occupancy(planes, 4),
            &normal_seed,
            &padded_seed
        );
        asig_granule_destroy(&normal);
        asig_granule_destroy(&padded);
    }
    else if (!strcmp(argv[1], "granulator"))
    {
        asig_granulator normal, padded;
        assert(asig_granulator_init(
            &normal,
            48000,
            FRAMES,
            &inputs.table,
            &inputs.env,
            parameter,
            .2,
            &normal_seed,
            NULL
        ) == ASIG_OK);
        assert(asig_granulator_init(
            &padded,
            48000,
            FRAMES,
            &inputs.table,
            &inputs.env,
            parameter,
            .2,
            &padded_seed,
            NULL
        ) == ASIG_OK);
        assert(asig_granulator_set_dur(&normal, .2, NULL) == ASIG_OK);
        assert(asig_granulator_set_dur(&padded, .2, NULL) == ASIG_OK);
        assert(asig_granulator_set_pos(&normal, 32768, NULL) == ASIG_OK);
        assert(asig_granulator_set_pos(&padded, 32768, NULL) == ASIG_OK);
        asig_sample **planes[] = {&padded.start_pos, &padded.gsize, &padded.gphase, &padded.lastppos};
        size_t lengths[] = {parameter, parameter, parameter, parameter};
        int normal_peak = peak_set_occupancy(planes, 4);
        if (packed_reference)
        {
            asig_sample **reference_planes[] = {
                &normal.start_pos,
                &normal.gsize,
                &normal.gphase,
                &normal.lastppos
            };
            repack(&normal.storage, reference_planes, lengths, 4, 0);
            normal_peak = peak_set_occupancy(reference_planes, 4);
        }

        if (!packed_reference)
        {
            repack(&padded.storage, planes, lengths, 4, PADDING);
        }

        measure(
            argv[1],
            parameter,
            mode,
            parameter,
            &normal.base.stream,
            &padded.base.stream,
            normal.base.data,
            padded.base.data,
            FRAMES,
            normal_peak,
            peak_set_occupancy(planes, 4),
            &normal_seed,
            &padded_seed
        );
        asig_granulator_destroy(&normal);
        asig_granulator_destroy(&padded);
    }
    else if (!strcmp(argv[1], "vocoder"))
    {
        asig_vocoder normal, padded;
        assert(asig_vocoder_init(&normal, 48000, FRAMES, &inputs.input, &inputs.input2, parameter, NULL) == ASIG_OK);
        assert(asig_vocoder_init(&padded, 48000, FRAMES, &inputs.input, &inputs.input2, parameter, NULL) == ASIG_OK);
        asig_sample **planes[] = {&padded.y1, &padded.y2, &padded.yy1, &padded.yy2, &padded.follow,
            &padded.b0, &padded.b2, &padded.a0, &padded.a1, &padded.a2};
        size_t lengths[] = {2 * parameter, 2 * parameter, 2 * parameter, 2 * parameter, parameter,
            parameter, parameter, parameter, parameter, parameter};
        int normal_peak = peak_set_occupancy(planes, 10);
        if (packed_reference)
        {
            asig_sample **reference_planes[] = {
                &normal.y1,
                &normal.y2,
                &normal.yy1,
                &normal.yy2,
                &normal.follow,
                &normal.b0,
                &normal.b2,
                &normal.a0,
                &normal.a1,
                &normal.a2
            };
            repack(&normal.storage, reference_planes, lengths, 10, 0);
            normal_peak = peak_set_occupancy(reference_planes, 10);
        }

        if (!packed_reference)
        {
            repack(&padded.storage, planes, lengths, 10, PADDING);
        }

        measure(
            argv[1],
            parameter,
            mode,
            parameter,
            &normal.base.stream,
            &padded.base.stream,
            normal.base.data,
            padded.base.data,
            FRAMES,
            normal_peak,
            peak_set_occupancy(planes, 10),
            NULL,
            NULL
        );
        asig_vocoder_destroy(&normal);
        asig_vocoder_destroy(&padded);
    }
    else if (!strcmp(argv[1], "bandsplit"))
    {
        asig_band_splitter normal, padded;
        assert(asig_band_splitter_init(&normal, 48000, FRAMES, &inputs.input, parameter, 200, 8000, NULL) == ASIG_OK);
        assert(asig_band_splitter_init(&padded, 48000, FRAMES, &inputs.input, parameter, 200, 8000, NULL) == ASIG_OK);
        if (mode)
        {
            assert(asig_band_splitter_set_q_stream(&normal, &inputs.control) == ASIG_OK);
            assert(asig_band_splitter_set_q_stream(&padded, &inputs.control) == ASIG_OK);
        }

        asig_sample **planes[] = {&padded.band_freqs, &padded.x1, &padded.x2, &padded.y1, &padded.y2,
            &padded.b0, &padded.b2, &padded.a0, &padded.a1, &padded.a2};
        size_t lengths[] = {parameter, parameter, parameter, parameter, parameter,
            parameter, parameter, parameter, parameter, parameter};
        int normal_peak = peak_set_occupancy(planes, 10);
        if (packed_reference)
        {
            asig_sample **reference_planes[] = {
                &normal.band_freqs,
                &normal.x1,
                &normal.x2,
                &normal.y1,
                &normal.y2,
                &normal.b0,
                &normal.b2,
                &normal.a0,
                &normal.a1,
                &normal.a2
            };
            repack(&normal.storage, reference_planes, lengths, 10, 0);
            normal_peak = peak_set_occupancy(reference_planes, 10);
        }

        if (!packed_reference)
        {
            repack(&padded.storage, planes, lengths, 10, PADDING);
        }

        measure(
            argv[1],
            parameter,
            mode,
            parameter,
            &normal.base.stream,
            &padded.base.stream,
            normal.base.samples,
            padded.base.samples,
            FRAMES * (size_t)parameter,
            normal_peak,
            peak_set_occupancy(planes, 10),
            NULL,
            NULL
        );
        asig_band_splitter_destroy(&normal);
        asig_band_splitter_destroy(&padded);
    }
    else if (!strcmp(argv[1], "oscbank"))
    {
        asig_osc_bank normal, padded;
        assert(asig_osc_bank_init(&normal, 48000, FRAMES, &inputs.table, parameter, 1, &normal_seed, NULL) == ASIG_OK);
        assert(asig_osc_bank_init(&padded, 48000, FRAMES, &inputs.table, parameter, 1, &padded_seed, NULL) == ASIG_OK);
        if (mode)
        {
            assert(asig_osc_bank_set_frnda(&normal, .2, NULL) == ASIG_OK);
            assert(asig_osc_bank_set_frnda(&padded, .2, NULL) == ASIG_OK);
            assert(asig_osc_bank_set_arnda(&normal, .3, NULL) == ASIG_OK);
            assert(asig_osc_bank_set_arnda(&padded, .3, NULL) == ASIG_OK);
        }

        asig_sample **planes[] = {&padded.pointer_pos, &padded.frequencies, &padded.f_old_values, &padded.f_values,
            &padded.f_diffs, &padded.a_old_values, &padded.a_values, &padded.a_diffs};
        size_t lengths[] = {parameter, parameter, parameter, parameter, parameter, parameter, parameter, parameter};
        int normal_peak = peak_set_occupancy(planes, 8);
        repack(&padded.workspace, planes, lengths, 8, PADDING);
        measure(
            argv[1],
            parameter,
            mode,
            parameter,
            &normal.base.stream,
            &padded.base.stream,
            normal.base.data,
            padded.base.data,
            FRAMES,
            normal_peak,
            peak_set_occupancy(planes, 8),
            &normal_seed,
            &padded_seed
        );
        asig_osc_bank_destroy(&normal);
        asig_osc_bank_destroy(&padded);
    }
    else if (!strcmp(argv[1], "pvdelay") || !strcmp(argv[1], "pvloops"))
    {
        assert(parameter >= 8 && (parameter & (parameter - 1)) == 0);
        int bins = parameter / 2;
        asig_pv_object source;
        assert(asig_pv_object_init(&source, 48000, FRAMES, parameter, 4, NULL, NULL, NULL) == ASIG_OK);
        for (int i = 0; i < FRAMES; i++)
        {
            source.count[i] = i == FRAMES - 1 ? parameter - 1 : parameter - parameter / 4;
        }

        for (int row = 0; row < 4; row++)
        {
            for (int i = 0; i < bins; i++)
            {
                source.pv.magn[row][i] = .1 + .01 * row + .01 * sin(i * .1);
                source.pv.freq[row][i] = i * (48000.0 / parameter);
            }
        }

        if (!strcmp(argv[1], "pvdelay"))
        {
            asig_sample *delays = calloc((size_t)bins + 1, sizeof(*delays));
            asig_sample *feedback = calloc((size_t)bins + 1, sizeof(*feedback));
            assert(delays && feedback);
            asig_table deltable, feedtable;
            asig_table_init(&deltable, delays, bins, 48000);
            asig_table_init(&feedtable, feedback, bins, 48000);
            asig_pv_delay normal, padded;
            assert(asig_pv_delay_init(&normal, 48000, FRAMES, &source.pv, &deltable, &feedtable, 1, NULL) == ASIG_OK);
            assert(asig_pv_delay_init(&padded, 48000, FRAMES, &source.pv, &deltable, &feedtable, 1, NULL) == ASIG_OK);
            for (int i = 0; i < bins; i++)
            {
                delays[i] = mode ? 1 + (i * 37) % (normal.num_frames - 1) : 2;
                feedback[i] = .3;
            }

            int count = 2 * padded.num_frames;
            asig_sample ***planes = malloc((size_t)count * sizeof(*planes));
            size_t *lengths = malloc((size_t)count * sizeof(*lengths));
            assert(planes && lengths);
            for (int i = 0; i < padded.num_frames; i++)
            {
                planes[i] = &padded.magn_buf[i];
                planes[i + padded.num_frames] = &padded.freq_buf[i];
                lengths[i] = lengths[i + padded.num_frames] = bins;
            }

            int normal_peak = peak_set_occupancy(planes, count);
            repack(&padded.workspace, planes, lengths, count, PADDING);
            for (int i = 0; i < normal.num_frames + 4; i++)
            {
                asig_pv_delay_process(&normal);
                asig_pv_delay_process(&padded);
            }

            measure(
                argv[1],
                parameter,
                mode,
                bins / FRAMES,
                &normal.base.stream,
                &padded.base.stream,
                normal.base.samples,
                padded.base.samples,
                (size_t)parameter * 4,
                normal_peak,
                peak_set_occupancy(planes, count),
                NULL,
                NULL
            );
            free(planes);
            free(lengths);
            asig_pv_delay_destroy(&normal);
            asig_pv_delay_destroy(&padded);
            free(delays);
            free(feedback);
        }
        else
        {
            asig_pv_buf_loops normal, padded;
            assert(asig_pv_buf_loops_init(&normal, 48000, FRAMES, &source.pv, 1, &normal_seed, NULL) == ASIG_OK);
            assert(asig_pv_buf_loops_init(&padded, 48000, FRAMES, &source.pv, 1, &padded_seed, NULL) == ASIG_OK);
            if (mode)
            {
                assert(asig_pv_buf_loops_set_low(&normal, .25, NULL) == ASIG_OK);
                assert(asig_pv_buf_loops_set_low(&padded, .25, NULL) == ASIG_OK);
                assert(asig_pv_buf_loops_set_high(&normal, 1.75, NULL) == ASIG_OK);
                assert(asig_pv_buf_loops_set_high(&padded, 1.75, NULL) == ASIG_OK);
            }

            int count = 2 + 2 * padded.num_frames;
            asig_sample ***planes = malloc((size_t)count * sizeof(*planes));
            size_t *lengths = malloc((size_t)count * sizeof(*lengths));
            assert(planes && lengths);
            planes[0] = &padded.speeds;
            planes[1] = &padded.pointers;
            lengths[0] = lengths[1] = bins;
            for (int i = 0; i < padded.num_frames; i++)
            {
                planes[i + 2] = &padded.magn_buf[i];
                planes[i + 2 + padded.num_frames] = &padded.freq_buf[i];
                lengths[i + 2] = lengths[i + 2 + padded.num_frames] = bins;
            }

            int normal_peak = peak_set_occupancy(planes, count);
            repack(&padded.workspace, planes, lengths, count, PADDING);
            for (int i = 0; i < normal.num_frames + 4; i++)
            {
                asig_pv_buf_loops_process(&normal);
                asig_pv_buf_loops_process(&padded);
            }

            measure(
                argv[1],
                parameter,
                mode,
                bins / FRAMES,
                &normal.base.stream,
                &padded.base.stream,
                normal.base.samples,
                padded.base.samples,
                (size_t)parameter * 4,
                normal_peak,
                peak_set_occupancy(planes, count),
                &normal_seed,
                &padded_seed
            );
            free(planes);
            free(lengths);
            asig_pv_buf_loops_destroy(&normal);
            asig_pv_buf_loops_destroy(&padded);
        }

        asig_pv_object_destroy(&source);
    }
    else
    {
        return 2;
    }

    return 0;
}
