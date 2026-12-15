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

#include "ir_win_sinc.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Precision-selected sin operation. */
#ifdef ASIG_USE_DOUBLE
#define FIR_SIN sin
#else
#define FIR_SIN sinf
#endif // ASIG_USE_DOUBLE

/* Precision-selected cos operation. */
#ifdef ASIG_USE_DOUBLE
#define FIR_COS cos
#else
#define FIR_COS cosf
#endif // ASIG_USE_DOUBLE

/* Precision-selected fabs operation. */
#ifdef ASIG_USE_DOUBLE
#define FIR_FABS fabs
#else
#define FIR_FABS fabsf
#endif // ASIG_USE_DOUBLE

/* Original half-window coefficients, with a repeated endpoint interpolation guard. */
static const asig_sample BLACKMAN2[258] = {0.0, 0.00001355457612407795, 0.00005422714831165853, 0.00012204424012042525, 0.00021705003118953348, 0.00033930631782219667, 0.0004888924578373699, 0.00066590529972627988, 0.00087045909615995898, 0.0011026854019042381, 0.0013627329562085205, 0.0016507675497451635, 0.001966971876186191, 0.0023115453685137038, 0.0026847040201710415, 0.0030866801911709624, 0.0035177223992877149, 0.0039780950964686118, 0.004468078430611172, 0.0049879679928611226, 0.0055380745505964057, 0.0061187237662708727, 0.0067302559023018349, 0.0073730255121936678, 0.0080474011180991928, 0.0087537648750297542, 0.0094925122219332442, 0.010264051519867853, 0.011068803677508544, 0.011907201764231275, 0.012779690611027246, 0.013686726399509554, 0.014628776239280425, 0.015606317733936455, 0.016619838535996113, 0.017669835891040944, 0.018756816171369962, 0.019881294399473233, 0.021043793761637002, 0.022244845112000651, 0.023484986467390646, 0.024764762493264474, 0.026084723981101995, 0.027445427317589366, 0.028847433945943753, 0.030291309819735913, 0.031777624849569003, 0.033306952342980187, 0.034879868437934558, 0.036496951530286398, 0.038158781695585731, 0.039865940105613923, 0.041619008440034494, 0.043418568293550078, 0.045265200578957936, 0.047159484926502321, 0.04910199907992175, 0.051093318289594611, 0.053134014703186641, 0.055224656754207603, 0.05736580854888524, 0.059558029251766974, 0.061801872470459936, 0.064097885639923663, 0.066446609406726198, 0.068848577013680551, 0.071304313685273069, 0.073814336014300028, 0.076379151350125907, 0.078999257188976796, 0.081675140566682625, 0.08440727745428013, 0.08719613215688693, 0.090042156716257177, 0.092945790317425406, 0.095907458699845349, 0.09892757357342627, 0.10200653203986923, 0.10514471601969966, 0.10834249168539431, 0.11160020890099166, 0.11491820066857752, 0.11829678258202875, 0.12173625228839696, 0.12523688895730928, 0.12879895275875847, 0.13242268434965018, 0.1361083043694708, 0.13985601294543293, 0.14366598920745235, 0.14753839081330203, 0.15147335348428598, 0.15547099055176727, 0.15953139251487919, 0.16365462660974361, 0.16784073639051059, 0.17208974132253127, 0.17640163638796383, 0.18077639170410914, 0.18521395215476394, 0.18971423703487098, 0.19427713970874003, 0.19890252728210264, 0.2035902402882592, 0.20834009238856521, 0.21315187008749686, 0.218025332462529, 0.22296021090904578, 0.22795620890049961, 0.23301300176402318, 0.2381302364716896, 0.24330753144760825, 0.24854447639103289, 0.25384063211565033, 0.25919553040520765, 0.26460867388562637, 0.27007953591374234, 0.27560756048280166, 0.28119216214482828, 0.28683272594997611, 0.29252860740296116, 0.29827913243666476, 0.30408359740298374, 0.30994126908099884, 0.31585138470251517, 0.3218131519950253, 0.32782574924213004, 0.33388832536144369, 0.33999999999999991, 0.34615986364716356, 0.35236697776504228, 0.35862037493638421, 0.36491905902993321, 0.37126200538320747, 0.37764816100265119, 0.38407644478110459, 0.39054574773252188, 0.39705493324385926, 0.40360283734404451, 0.41018826898992783, 0.41681001036910403, 0.42346681721948765, 0.43015741916550887, 0.43688052007079137, 0.44363479840716119, 0.45041890763982673, 0.45723147662855934, 0.46407111004469437, 0.47093638880376354, 0.47782587051356035, 0.4847380899374274, 0.49167155947254987, 0.49862476964302743, 0.50559618960748731, 0.51258426768099419, 0.51958743187100298, 0.526604090427091, 0.53363263240419834, 0.54067142823909731, 0.5477188303398014, 0.55477317368762102, 0.5618327764515586, 0.56889594061473336, 0.57596095261251634, 0.58302608398204925, 0.59008959202281352, 0.5971497204679086, 0.60420470016569239, 0.61125274977143074, 0.61829207644859363, 0.62532087657943414, 0.63233733648447599, 0.63933963315053088, 0.64632593496686574, 0.65329440246912585, 0.66024318909062385, 0.66717044192059383, 0.67407430246900757, 0.68095290743754511, 0.68780438949630818, 0.69462687806585954, 0.70141850010417084, 0.70817738089805216, 0.71490164485864349, 0.72158941632053231, 0.7282388203440715, 0.73484798352045921, 0.74141503477914861, 0.74793810619714429, 0.75441533380975301, 0.76084485842234006, 0.76722482642265344, 0.77355339059327366, 0.77982871092374229, 0.78604895542192688, 0.7922123009241796, 0.79831693390384428, 0.80436105127766677, 0.81034286120967125, 0.81626058391205358, 0.82211245244265874, 0.82789671349859684, 0.83361162820556423, 0.83925547290243352, 0.84482653992067935, 0.85032313835820861, 0.85574359484716933, 0.86108625431531149, 0.86634948074047979, 0.87153165789781828, 0.87663119009927604, 0.88164650292500113, 0.88657604394621592, 0.89141828343917606, 0.89617171508981341, 0.90083485668867092, 0.90540625081574555, 0.90988446551485458, 0.91426809495715211, 0.9185557600934271, 0.92274610929481327, 0.92683781898156326, 0.93082959423952683, 0.93472016942399416, 0.93850830875056723, 0.94219280687272511, 0.94577248944576608, 0.94924621367680617, 0.9526128688605292, 0.95587137690038915, 0.95902069281497004, 0.96205980522922363, 0.96498773685030803, 0.96780354492775944, 0.97050632169774165, 0.97309519481112294, 0.97556932774514038, 0.97792792019842123, 0.9801702084691396, 0.98229546581609617, 0.98430300280251803, 0.98619216762238726, 0.98796234640911229, 0.98961296352637218, 0.99114348184096723, 0.99255340297752515, 0.99384226755491845, 0.99500965540426034, 0.99605518576835683, 0.99697851748250432, 0.99777934913652766, 0.99845741921797138, 0.99901250623636195, 0.99944442882846996, 0.99975304584451585, 0.99993825641526857, 1.0, 1.0};

static void ir_win_sinc_create_impulse(asig_ir_win_sinc *self, asig_sample freq, asig_sample bandwidth)
{
    int i, half, ipart;
    asig_sample val, fpart, sum, invSum, env, envPointer, envPointerScaling, sincScaling, w;

    half = self->order / 2;
    sum = 0.0;
    envPointerScaling = 1.0 / self->size * 512.0;
    sincScaling = self->order / 2.0;

    if (freq < 1)
    {
        freq = 1.0;
    }
    else if (freq > (self->base.sr * 0.5))
    {
        freq = self->base.sr * 0.5;
    }

    if (bandwidth < 1)
    {
        bandwidth = 1.0;
    }
    else if (bandwidth > (self->base.sr * 0.5))
    {
        bandwidth = self->base.sr * 0.5;
    }

    if (self->filter_type <= 1)
    {
        w = 6.283185307179586476925286766559 * freq / self->base.sr;
    }
    else
    {
        w = 6.283185307179586476925286766559 * (freq - bandwidth / 2.0) / self->base.sr;
    }

    /* LOWPASS */
    for (i = 0; i < half; i++)
    {
        envPointer = i * envPointerScaling;
        ipart = (int)envPointer;
        fpart = envPointer - ipart;
        env = BLACKMAN2[ipart] * (1.0 - fpart) + BLACKMAN2[ipart + 1] * fpart;
        val = FIR_SIN(w * (i - sincScaling)) / (i - sincScaling) * env;
        sum += val;
        self->impulse[i] = val;
    }

    sum *= 2.0;
    sum += w;
    invSum = 1.0 / sum;
    self->impulse[half] = w * invSum;

    for (i = 0; i < half; i++)
    {
        self->impulse[i] *= invSum;
    }

    for (i = half + 1; i < self->size; i++)
    {
        self->impulse[i] = self->impulse[self->order - i];
    }

    /* HIGHPASS */
    if (self->filter_type == 1)
    {
        for (i = 0; i < self->size; i++)
        {
            self->impulse[i] = -self->impulse[i];
        }

        self->impulse[half] = self->impulse[half] + 1.0;
    }

    /* BANDREJECT */
    if (self->filter_type >= 2)
    {
        sum = 0.0;
        w = 6.283185307179586476925286766559 * (freq + bandwidth / 2.0) / self->base.sr;

        for (i = 0; i < half; i++)
        {
            envPointer = i * envPointerScaling;
            ipart = (int)envPointer;
            fpart = envPointer - ipart;
            env = BLACKMAN2[ipart] * (1.0 - fpart) + BLACKMAN2[ipart + 1] * fpart;
            val = FIR_SIN(w * (i - sincScaling)) / (i - sincScaling) * env;
            sum += val;
            self->impulse_tmp[i] = val;
        }

        sum *= 2.0;
        sum += w;
        invSum = 1.0 / sum;
        self->impulse_tmp[half] = w * invSum;

        for (i = 0; i < half; i++)
        {
            self->impulse_tmp[i] *= invSum;
        }

        for (i = half + 1; i < self->size; i++)
        {
            self->impulse_tmp[i] = self->impulse_tmp[self->order - i];
        }

        for (i = 0; i < self->size; i++)
        {
            self->impulse_tmp[i] = -self->impulse_tmp[i];
        }

        self->impulse_tmp[half] = self->impulse_tmp[half] + 1.0;

        for (i = 0; i < self->size; i++)
        {
            self->impulse[i] = self->impulse[i] + self->impulse_tmp[i];
        }

        /* BANDPASS */
        if (self->filter_type == 3)
        {
            for (i = 0; i < self->size; i++)
            {
                self->impulse[i] = -self->impulse[i];
            }

            self->impulse[half] = self->impulse[half] + 1.0;
        }
    }
}


static void ir_win_sinc_filters(asig_ir_win_sinc *self)
{
    int i, j, tmp_count;
    asig_sample freq, bw;

    const asig_sample *in = self->input->data;

    if (self->freq_stream == NULL)
    {
        freq = self->freq;
    }
    else
    {
        asig_sample *fr = self->freq_stream->data;
        freq = fr[0];
    }

    if (self->bandwidth_stream == NULL)
    {
        bw = self->bandwidth;
    }
    else
    {
        asig_sample *band = self->bandwidth_stream->data;
        bw = band[0];
    }

    if (freq != self->last_freq || bw != self->last_bandwidth || self->changed == 1)
    {
        ir_win_sinc_create_impulse(self, freq, bw);
        self->last_freq = freq;
        self->last_bandwidth = bw;
        self->changed = 0;
    }

    for (i = 0; i < self->base.bufsize; i++)
    {
        self->base.data[i] = 0.0;
        tmp_count = self->count;

        for (j = 0; j < self->size; j++)
        {
            if (tmp_count < 0)
            {
                tmp_count += self->size;
            }

            self->base.data[i] += self->input_tmp[tmp_count--] * self->impulse[j];
        }

        self->count++;

        if (self->count == self->size)
        {
            self->count = 0;
        }

        self->input_tmp[self->count] = in[i];
    }
}

static void process_callback(void *object)
{
    asig_ir_win_sinc_process(object);
}

asig_status asig_ir_win_sinc_init(
    asig_ir_win_sinc *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int order,
    int filter_type,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (order <= 0 || order >= INT_MAX - 1)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    order += order % 2;
    int size = order + 1;
    if ((size_t)size > SIZE_MAX / sizeof(asig_sample))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->input = input;
    self->size = size;
    self->order = order;
    self->input_tmp = selected.alloc(selected.context, (size_t)size * sizeof(asig_sample));
    if (!self->input_tmp)
    {
        asig_ir_win_sinc_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->input_tmp, 0, (size_t)size * sizeof(asig_sample));
    self->impulse = selected.alloc(selected.context, (size_t)size * sizeof(asig_sample));
    if (!self->impulse)
    {
        asig_ir_win_sinc_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->impulse, 0, (size_t)size * sizeof(asig_sample));
    self->impulse_tmp = selected.alloc(selected.context, (size_t)size * sizeof(asig_sample));
    if (!self->impulse_tmp)
    {
        asig_ir_win_sinc_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    memset(self->impulse_tmp, 0, (size_t)size * sizeof(asig_sample));
    self->filter_type = filter_type;
    self->freq = 1000;
    self->last_freq = -1;
    self->bandwidth = 500;
    self->last_bandwidth = -1;

    return ASIG_OK;
}

asig_status asig_ir_win_sinc_init_from_server(
    asig_ir_win_sinc *self,
    const asig_server *server,
    const asig_stream *input,
    int order,
    int filter_type,
    const asig_allocator *allocator
)
{
    return asig_ir_win_sinc_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        order,
        filter_type,
        allocator
    );
}

void asig_ir_win_sinc_destroy(asig_ir_win_sinc *self)
{
    if (!self)
    {
        return;
    }

    if (self->input_tmp)
    {
        self->base.allocator.free(self->base.allocator.context, self->input_tmp);
    }

    if (self->impulse)
    {
        self->base.allocator.free(self->base.allocator.context, self->impulse);
    }

    if (self->impulse_tmp)
    {
        self->base.allocator.free(self->base.allocator.context, self->impulse_tmp);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_ir_win_sinc_set_input(asig_ir_win_sinc *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize) || input->data == self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_ir_win_sinc_set_freq(asig_ir_win_sinc *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = NULL;

    return ASIG_OK;
}

asig_status asig_ir_win_sinc_set_freq_stream(asig_ir_win_sinc *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq_stream = source;

    return ASIG_OK;
}

asig_status asig_ir_win_sinc_set_bandwidth(asig_ir_win_sinc *self, double value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->bandwidth = value;
    self->bandwidth_stream = NULL;

    return ASIG_OK;
}

asig_status asig_ir_win_sinc_set_bandwidth_stream(asig_ir_win_sinc *self, const asig_stream *source)
{
    if (!self || !self->base.data || (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->bandwidth_stream = source;

    return ASIG_OK;
}

asig_status asig_ir_win_sinc_set_type(asig_ir_win_sinc *self, int value)
{
    if (!self || !self->base.data)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->filter_type = value;
    self->changed = 1;

    return ASIG_OK;
}

void asig_ir_win_sinc_process(asig_ir_win_sinc *self)
{
    ir_win_sinc_filters(self);
    self->base.postprocess(&self->base);
}
