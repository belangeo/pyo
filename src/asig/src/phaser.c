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

#include "phaser.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Build-selected mathematical operations preserve legacy sample precision. */
#ifdef ASIG_USE_DOUBLE
#define FILTER_EXP exp
#else
#define FILTER_EXP expf
#endif // ASIG_USE_DOUBLE

/* Original stage-indexed half-cosine coefficients. */
static const asig_sample HALF_COS_ARRAY[513] = {1.0, 0.99998110153278696, 0.99992440684545181, 0.99982991808087995, 0.99969763881045715, 0.99952757403393411, 0.99931973017923825, 0.99907411510222999, 0.99879073808640628, 0.99846960984254973, 0.99811074250832332, 0.99771414964781235, 0.99727984625101107, 0.99680784873325645, 0.99629817493460782, 0.99575084411917214, 0.99516587697437664, 0.99454329561018584, 0.99388312355826691, 0.9931853857710996, 0.99245010862103322, 0.99167731989928998, 0.99086704881491472, 0.99001932599367026, 0.98913418347688054, 0.98821165472021921, 0.9872517745924454, 0.98625457937408512, 0.98522010675606064, 0.98414839583826585, 0.98303948712808786, 0.98189342253887657, 0.98071024538836005, 0.97949000039700762, 0.97823273368633901, 0.9769384927771817, 0.97560732658787452, 0.97423928543241856, 0.97283442101857576, 0.97139278644591409, 0.96991443620380113, 0.96839942616934394, 0.96684781360527761, 0.96525965715780015, 0.96363501685435693, 0.96197395410137099, 0.96027653168192206, 0.95854281375337425, 0.95677286584495025, 0.95496675485525528, 0.95312454904974775, 0.95124631805815985, 0.94933213287186513, 0.94738206584119555, 0.94539619067270686, 0.9433745824263926, 0.94131731751284708, 0.9392244736903772, 0.93709613006206383, 0.9349323670727715, 0.93273326650610799, 0.93049891148133324, 0.92822938645021758, 0.92592477719384991, 0.92358517081939495, 0.92121065575680161, 0.91880132175545981, 0.91635725988080907, 0.91387856251089561, 0.91136532333288145, 0.90881763733950294, 0.9062356008254806, 0.90361931138387919, 0.90096886790241915, 0.89828437055973898, 0.89556592082160869, 0.89281362143709486, 0.89002757643467667, 0.88720789111831455, 0.8843546720634694, 0.88146802711307481, 0.87854806537346075, 0.87559489721022943, 0.8726086342440843, 0.86958938934661101, 0.86653727663601088, 0.86345241147278784, 0.86033491045538835, 0.85718489141579368, 0.85400247341506719, 0.8507877767388532, 0.84754092289283123, 0.8442620345981231, 0.84095123578665476, 0.8376086515964718, 0.83423440836700968, 0.83082863363431847, 0.82739145612624232, 0.82392300575755428, 0.82042341362504534, 0.81689281200256991, 0.81333133433604599, 0.80973911523841147, 0.80611629048453592, 0.80246299700608914, 0.79877937288636502, 0.7950655573550629, 0.79132169078302494, 0.78754791467693042, 0.78374437167394739, 0.77991120553634141, 0.77604856114604148, 0.77215658449916424, 0.76823542270049605, 0.76428522395793219, 0.7603061375768756, 0.75629831395459302, 0.75226190457453135, 0.74819706200059122, 0.7441039398713607, 0.73998269289430851, 0.73583347683993672, 0.73165644853589207, 0.72745176586103977, 0.72321958773949491, 0.71896007413461649, 0.71467338604296105, 0.71035968548819706, 0.70601913551498185, 0.70165190018279788, 0.69725814455975277, 0.69283803471633953, 0.68839173771916018, 0.68391942162461061, 0.6794212554725293, 0.67489740927980701, 0.67034805403396192, 0.66577336168667567, 0.66117350514729512, 0.65654865827629605, 0.65189899587871258, 0.64722469369752944, 0.6425259284070397, 0.63780287760616672, 0.63305571981175202, 0.62828463445180749, 0.62348980185873359, 0.61867140326250347, 0.61382962078381298, 0.60896463742719675, 0.60407663707411186, 0.59916580447598711, 0.59423232524724023, 0.58927638585826192, 0.58429817362836856, 0.57929787671872113, 0.57427568412521424, 0.56923178567133192, 0.56416637200097319, 0.55907963457124654, 0.55397176564523298, 0.5488429582847193, 0.5436934063429012, 0.53852330445705543, 0.53333284804118442, 0.52812223327862839, 0.52289165711465235, 0.51764131724900009, 0.51237141212842374, 0.50708214093918114, 0.50177370359950879, 0.49644630075206486, 0.49110013375634509, 0.48573540468107329, 0.48035231629656205, 0.47495107206705045, 0.46953187614301212, 0.46409493335344021, 0.45864044919810504, 0.45316862983978612, 0.44767968209648135, 0.44217381343358825, 0.43665123195606403, 0.43111214640055828, 0.42555676612752463, 0.41998530111330729, 0.41439796194220363, 0.40879495979850627, 0.40317650645851943, 0.39754281428255606, 0.3918940962069094, 0.38623056573580644, 0.38055243693333718, 0.3748599244153632, 0.36915324334140731, 0.36343260940651945, 0.35769823883312568, 0.35195034836285416, 0.34618915524834432, 0.34041487724503472, 0.33462773260293199, 0.32882794005836308, 0.32301571882570607, 0.31719128858910622, 0.31135486949417079, 0.30550668213964982, 0.29964694756909749, 0.29377588726251663, 0.28789372312798917, 0.28200067749328667, 0.27609697309746906, 0.27018283308246382, 0.26425848098463345, 0.25832414072632598, 0.25238003660741054, 0.24642639329680122, 0.24046343582396335, 0.23449138957040974, 0.22851048026118126, 0.22252093395631445, 0.21652297704229864, 0.21051683622351761, 0.20450273851368242, 0.19848091122724945, 0.19245158197082995, 0.18641497863458675, 0.1803713293836198, 0.17432086264934399, 0.16826380712085329, 0.16220039173627876, 0.15613084567413366, 0.1500553983446527, 0.14397427938112045, 0.13788771863119115, 0.13179594614820278, 0.12569919218247999, 0.11959768717263308, 0.11349166173684638, 0.10738134666416307, 0.10126697290576155, 0.095148771566225324, 0.089026973894809708, 0.082901811276699419, 0.076773515224264705, 0.070642317368309157, 0.064508449449316344, 0.058372143308689985, 0.052233630879990445, 0.046093144180169916, 0.039950915300801082, 0.033807176399306589, 0.027662159690182372, 0.021516097436222258, 0.01536922193973846, 0.0092217655337806046, 0.0030739605733557966, -0.0030739605733554522, -0.0092217655337804832, -0.015369221939738116, -0.021516097436222133, -0.027662159690182025, -0.033807176399306464, -0.039950915300800735, -0.046093144180169791, -0.052233630879990098, -0.05837214330868986, -0.064508449449316232, -0.07064231736830906, -0.076773515224264371, -0.082901811276699308, -0.089026973894809375, -0.095148771566225213, -0.10126697290576121, -0.10738134666416296, -0.11349166173684605, -0.11959768717263299, -0.12569919218247966, -0.13179594614820267, -0.13788771863119104, -0.14397427938112034, -0.15005539834465259, -0.15613084567413354, -0.16220039173627843, -0.16826380712085318, -0.17432086264934366, -0.18037132938361969, -0.18641497863458642, -0.19245158197082984, -0.19848091122724912, -0.20450273851368231, -0.21051683622351727, -0.21652297704229853, -0.22252093395631434, -0.22851048026118118, -0.23449138957040966, -0.24046343582396323, -0.24642639329680088, -0.25238003660741043, -0.25832414072632565, -0.26425848098463334, -0.27018283308246349, -0.27609697309746895, -0.28200067749328633, -0.28789372312798905, -0.2937758872625163, -0.29964694756909738, -0.30550668213964971, -0.31135486949417068, -0.31719128858910589, -0.32301571882570601, -0.32882794005836274, -0.33462773260293188, -0.34041487724503444, -0.3461891552483442, -0.35195034836285388, -0.35769823883312557, -0.36343260940651911, -0.3691532433414072, -0.37485992441536287, -0.38055243693333707, -0.38623056573580633, -0.39189409620690935, -0.39754281428255578, -0.40317650645851938, -0.408794959798506, -0.41439796194220352, -0.41998530111330723, -0.42555676612752458, -0.43111214640055795, -0.43665123195606392, -0.44217381343358819, -0.44767968209648107, -0.45316862983978584, -0.45864044919810493, -0.46409493335344015, -0.46953187614301223, -0.47495107206704995, -0.48035231629656183, -0.4857354046810729, -0.49110013375634509, -0.4964463007520647, -0.50177370359950857, -0.5070821409391808, -0.51237141212842352, -0.51764131724899998, -0.52289165711465191, -0.52812223327862795, -0.53333284804118419, -0.53852330445705532, -0.5436934063429012, -0.54884295828471885, -0.55397176564523276, -0.55907963457124621, -0.56416637200097308, -0.5692317856713317, -0.57427568412521401, -0.57929787671872079, -0.58429817362836844, -0.5892763858582617, -0.5942323252472399, -0.59916580447598666, -0.60407663707411174, -0.60896463742719653, -0.61382962078381298, -0.61867140326250303, -0.62348980185873337, -0.62828463445180716, -0.6330557198117519, -0.6378028776061665, -0.64252592840703937, -0.64722469369752911, -0.65189899587871247, -0.65654865827629583, -0.66117350514729478, -0.66577336168667522, -0.67034805403396169, -0.67489740927980679, -0.6794212554725293, -0.68391942162461028, -0.68839173771915996, -0.6928380347163392, -0.69725814455975266, -0.70165190018279777, -0.70601913551498163, -0.71035968548819683, -0.71467338604296105, -0.71896007413461638, -0.72321958773949468, -0.72745176586103955, -0.73165644853589207, -0.73583347683993661, -0.73998269289430874, -0.74410393987136036, -0.74819706200059111, -0.75226190457453113, -0.75629831395459302, -0.76030613757687548, -0.76428522395793208, -0.76823542270049594, -0.77215658449916424, -0.77604856114604126, -0.77991120553634119, -0.78374437167394717, -0.78754791467693031, -0.79132169078302472, -0.7950655573550629, -0.79877937288636469, -0.80246299700608903, -0.80611629048453581, -0.80973911523841147, -0.81333133433604599, -0.8168928120025698, -0.82042341362504512, -0.82392300575755417, -0.82739145612624221, -0.83082863363431825, -0.83423440836700946, -0.8376086515964718, -0.84095123578665465, -0.8442620345981231, -0.84754092289283089, -0.85078777673885309, -0.85400247341506696, -0.85718489141579368, -0.86033491045538824, -0.86345241147278773, -0.86653727663601066, -0.86958938934661101, -0.87260863424408419, -0.87559489721022921, -0.87854806537346053, -0.88146802711307481, -0.88435467206346929, -0.88720789111831455, -0.89002757643467667, -0.89281362143709475, -0.89556592082160857, -0.89828437055973898, -0.90096886790241903, -0.90361931138387908, -0.90623560082548038, -0.90881763733950294, -0.91136532333288134, -0.9138785625108955, -0.91635725988080885, -0.91880132175545981, -0.92121065575680139, -0.92358517081939495, -0.9259247771938498, -0.92822938645021758, -0.93049891148133312, -0.93273326650610799, -0.9349323670727715, -0.93709613006206383, -0.93922447369037709, -0.94131731751284708, -0.9433745824263926, -0.94539619067270697, -0.94738206584119544, -0.94933213287186502, -0.95124631805815973, -0.95312454904974775, -0.95496675485525517, -0.95677286584495025, -0.95854281375337413, -0.96027653168192206, -0.96197395410137099, -0.96363501685435693, -0.96525965715780004, -0.9668478136052775, -0.96839942616934394, -0.96991443620380113, -0.97139278644591398, -0.97283442101857565, -0.97423928543241844, -0.97560732658787452, -0.9769384927771817, -0.9782327336863389, -0.97949000039700751, -0.98071024538836005, -0.98189342253887657, -0.98303948712808775, -0.98414839583826574, -0.98522010675606064, -0.98625457937408501, -0.9872517745924454, -0.98821165472021921, -0.98913418347688054, -0.99001932599367015, -0.99086704881491472, -0.99167731989928998, -0.99245010862103311, -0.99318538577109949, -0.99388312355826691, -0.99454329561018584, -0.99516587697437653, -0.99575084411917214, -0.99629817493460782, -0.99680784873325645, -0.99727984625101107, -0.99771414964781235, -0.99811074250832332, -0.99846960984254973, -0.99879073808640628, -0.99907411510222999, -0.99931973017923825, -0.99952757403393411, -0.99969763881045715, -0.99982991808087995, -0.99992440684545181, -0.99998110153278685, -1.0, -1.0};

static asig_sample phaser_clip(asig_sample x)
{
    if (x < -1.0)
    {
        return -1.0;
    }
    else if (x > 1.0)
    {
        return 1.0;
    }
    else
    {
        return x;
    }

}

static void phaser_compute_variables(asig_phaser *self, asig_sample freq, asig_sample spread, asig_sample q)
{
    int i, ipart;
    asig_sample radius, angle, fr, qfactor, pos, fpart;

    qfactor = 1.0 / q * self->minus_pi_on_sr;
    fr = freq;

    for (i = 0; i < self->stages; i++)
    {
        if (fr <= 20)
        {
            fr = 20;
        }
        else if (fr >= self->half_sr)
        {
            fr = self->half_sr;
        }

        radius = FILTER_EXP(fr * qfactor);
        angle = fr * self->two_pi_on_sr;

        self->alpha[i] = radius * radius;

        pos = angle * self->norm_arr_pos;
        if (!isfinite(pos))
        {
            pos = 0;
        }

        ipart = (int)pos;
        fpart = pos - ipart;
        self->beta[i] = -2.0 * radius * (HALF_COS_ARRAY[i] + (HALF_COS_ARRAY[i + 1] - HALF_COS_ARRAY[i]) * fpart);
        fr *= spread;
    }
}

static void phaser_filters_iii(asig_phaser *self)
{
    asig_sample val;
    int i, j;
    const asig_sample *in = self->input->data;

    if ((self->feedback_stream != NULL) == 0)
    {
        asig_sample feed = phaser_clip(self->feedback);

        for (i = 0; i < self->base.bufsize; i++)
        {
            self->tmp = in[i] + self->tmp * feed;

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
    else
    {
        const asig_sample *feed = self->feedback_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            self->tmp = in[i] + self->tmp * phaser_clip(feed[i]);

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
}

static void phaser_filters_aii(asig_phaser *self)
{
    asig_sample val;
    int i, j;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    asig_sample spread = self->spread;
    asig_sample q = self->q;

    if ((self->feedback_stream != NULL) == 0)
    {
        asig_sample feed = phaser_clip(self->feedback);

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq[i], spread, q);
            self->tmp = in[i] + self->tmp * feed;

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
    else
    {
        const asig_sample *feed = self->feedback_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq[i], spread, q);
            self->tmp = in[i] + self->tmp * phaser_clip(feed[i]);

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
}

static void phaser_filters_iai(asig_phaser *self)
{
    asig_sample val;
    int i, j;
    const asig_sample *in = self->input->data;
    asig_sample freq = self->freq;
    const asig_sample *spread = self->spread_stream->data;
    asig_sample q = self->q;

    if ((self->feedback_stream != NULL) == 0)
    {
        asig_sample feed = phaser_clip(self->feedback);

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq, spread[i], q);
            self->tmp = in[i] + self->tmp * feed;

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
    else
    {
        const asig_sample *feed = self->feedback_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq, spread[i], q);
            self->tmp = in[i] + self->tmp * phaser_clip(feed[i]);

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
}

static void phaser_filters_aai(asig_phaser *self)
{
    asig_sample val;
    int i, j;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    const asig_sample *spread = self->spread_stream->data;
    asig_sample q = self->q;

    if ((self->feedback_stream != NULL) == 0)
    {
        asig_sample feed = phaser_clip(self->feedback);

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq[i], spread[i], q);
            self->tmp = in[i] + self->tmp * feed;

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
    else
    {
        const asig_sample *feed = self->feedback_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq[i], spread[i], q);
            self->tmp = in[i] + self->tmp * phaser_clip(feed[i]);

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
}

static void phaser_filters_iia(asig_phaser *self)
{
    asig_sample val;
    int i, j;
    const asig_sample *in = self->input->data;
    asig_sample freq = self->freq;
    asig_sample spread = self->spread;
    const asig_sample *q = self->q_stream->data;

    if ((self->feedback_stream != NULL) == 0)
    {
        asig_sample feed = phaser_clip(self->feedback);

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq, spread, q[i]);
            self->tmp = in[i] + self->tmp * feed;

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
    else
    {
        const asig_sample *feed = self->feedback_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq, spread, q[i]);
            self->tmp = in[i] + self->tmp * phaser_clip(feed[i]);

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
}

static void phaser_filters_aia(asig_phaser *self)
{
    asig_sample val;
    int i, j;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    asig_sample spread = self->spread;
    const asig_sample *q = self->q_stream->data;

    if ((self->feedback_stream != NULL) == 0)
    {
        asig_sample feed = phaser_clip(self->feedback);

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq[i], spread, q[i]);
            self->tmp = in[i] + self->tmp * feed;

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
    else
    {
        const asig_sample *feed = self->feedback_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq[i], spread, q[i]);
            self->tmp = in[i] + self->tmp * phaser_clip(feed[i]);

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
}

static void phaser_filters_iaa(asig_phaser *self)
{
    asig_sample val;
    int i, j;
    const asig_sample *in = self->input->data;
    asig_sample freq = self->freq;
    const asig_sample *spread = self->spread_stream->data;
    const asig_sample *q = self->q_stream->data;

    if ((self->feedback_stream != NULL) == 0)
    {
        asig_sample feed = phaser_clip(self->feedback);

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq, spread[i], q[i]);
            self->tmp = in[i] + self->tmp * feed;

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
    else
    {
        const asig_sample *feed = self->feedback_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq, spread[i], q[i]);
            self->tmp = in[i] + self->tmp * phaser_clip(feed[i]);

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
}

static void phaser_filters_aaa(asig_phaser *self)
{
    asig_sample val;
    int i, j;
    const asig_sample *in = self->input->data;
    const asig_sample *freq = self->freq_stream->data;
    const asig_sample *spread = self->spread_stream->data;
    const asig_sample *q = self->q_stream->data;

    if ((self->feedback_stream != NULL) == 0)
    {
        asig_sample feed = phaser_clip(self->feedback);

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq[i], spread[i], q[i]);
            self->tmp = in[i] + self->tmp * feed;

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
    else
    {
        const asig_sample *feed = self->feedback_stream->data;

        for (i = 0; i < self->base.bufsize; i++)
        {
            phaser_compute_variables(self, freq[i], spread[i], q[i]);
            self->tmp = in[i] + self->tmp * phaser_clip(feed[i]);

            for (j = 0; j < self->stages; j++)
            {
                val = self->tmp + (self->y1[j] * -self->beta[j]) + (self->y2[j] * -self->alpha[j]);
                self->tmp = (val * self->alpha[j]) + (self->y1[j] * self->beta[j]) + self->y2[j];
                self->y2[j] = self->y1[j];
                self->y1[j] = val;
            }

            self->base.data[i] = self->tmp;
        }
    }
}

static void phaser_select_mode(asig_phaser *self)
{
    int procmode;
    procmode = (self->freq_stream != NULL) + (self->spread_stream != NULL) * 10 + (self->q_stream != NULL) * 100;

    switch (procmode)
    {
        case 0:
            phaser_compute_variables(self, self->freq, self->spread, self->q);
            self->process = phaser_filters_iii;
            break;

        case 1:
            self->process = phaser_filters_aii;
            break;

        case 10:
            self->process = phaser_filters_iai;
            break;

        case 11:
            self->process = phaser_filters_aai;
            break;

        case 100:
            self->process = phaser_filters_iia;
            break;

        case 101:
            self->process = phaser_filters_aia;
            break;

        case 110:
            self->process = phaser_filters_iaa;
            break;

        case 111:
            self->process = phaser_filters_aaa;
            break;
    }

}

static void process_callback(void *object)
{
    asig_phaser_process(object);
}

static asig_status phaser_prepare(asig_phaser *self, int stages)
{
    if (!self || !self->base.data || stages <= 0 || stages > INT_MAX / 4 || stages > 512 ||
        (size_t)stages > (SIZE_MAX / sizeof(asig_sample) - 2) / 4)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    size_t count = (size_t)stages * 4;
    asig_sample *storage = self->base.allocator.alloc(self->base.allocator.context, count * sizeof(*storage));
    if (!storage)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    memset(storage, 0, count * sizeof(*storage));
    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    self->storage = storage;
    self->y1 = storage;
    self->y2 = storage + (size_t)stages * 1;
    self->alpha = storage + (size_t)stages * 2;
    self->beta = storage + (size_t)stages * 3;
    self->stages = stages;

    return ASIG_OK;
}

asig_status asig_phaser_init(
    asig_phaser *self,
    double sample_rate,
    int frames,
    const asig_stream *input,
    int stages,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_stream_is_valid(input, frames))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_object_init(&self->base, sample_rate, frames, &selected, process_callback, self);
    if (status != ASIG_OK)
    {
        return status;
    }

    self->tmp = 0.0;
    self->stages = 8;
    self->half_sr = (asig_sample)self->base.sr * 0.49;
    self->minus_pi_on_sr = -3.1415926535897932384626433832795 / self->base.sr;
    self->two_pi_on_sr = 6.283185307179586476925286766559 / self->base.sr;
    self->norm_arr_pos = 1.0 / 3.1415926535897932384626433832795 * 512.0;
    self->freq = 1000.0;
    self->spread = 1.0;
    self->q = 10.0;
    self->feedback = 0.0;
    self->stages = stages;
    self->input = input;
    status = phaser_prepare(self, stages);
    if (status != ASIG_OK)
    {
        asig_phaser_destroy(self);

        return status;
    }

    phaser_select_mode(self);

    return ASIG_OK;
}

asig_status asig_phaser_init_from_server(
    asig_phaser *self,
    const asig_server *server,
    const asig_stream *input,
    int stages,
    const asig_allocator *allocator
)
{
    return asig_phaser_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        input,
        stages,
        allocator
    );
}

void asig_phaser_destroy(asig_phaser *self)
{
    if (!self)
    {
        return;
    }

    if (self->storage)
    {
        self->base.allocator.free(self->base.allocator.context, self->storage);
    }

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_phaser_process(asig_phaser *self)
{
    self->process(self);
    self->base.postprocess(&self->base);
}

asig_status asig_phaser_set_input(asig_phaser *self, const asig_stream *input)
{
    if (!self || !self->base.data || !asig_stream_is_valid(input, self->base.bufsize))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->input = input;

    return ASIG_OK;
}

asig_status asig_phaser_set_freq(asig_phaser *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->freq = value;
    self->freq_stream = source;
    phaser_select_mode(self);

    return ASIG_OK;
}

asig_status asig_phaser_set_spread(asig_phaser *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->spread = value;
    self->spread_stream = source;
    phaser_select_mode(self);

    return ASIG_OK;
}

asig_status asig_phaser_set_q(asig_phaser *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->q = value;
    self->q_stream = source;
    phaser_select_mode(self);

    return ASIG_OK;
}

asig_status asig_phaser_set_feedback(asig_phaser *self, double value, const asig_stream *source)
{
    if (!self || !self->base.data ||
        (source && !asig_stream_is_valid(source, self->base.bufsize)))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->feedback = value;
    self->feedback_stream = source;
    phaser_select_mode(self);

    return ASIG_OK;
}

