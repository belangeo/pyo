/*
 * Functions for 3D VBAP processing based on work by Ville Pulkki.
 * (c) Ville Pulkki - 2.2.1999 Helsinki University of Technology.
 * Updated by belangeo, 2017.
 */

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

#include "vbap.h"

#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <limits.h>

/* Original geometry constants at double precision. */
#define VBAP_PI 3.14159265358979323846
/* Full-cycle angle in radians. */
#define VBAP_TWO_PI (VBAP_PI * 2.0)
/* Minimum accepted triplet volume-to-side ratio. */
#define VBAP_MIN_VOLUME 0.01
/* Degrees-to-radians conversion rounded to the original float precision. */
static const float ang_to_rad = (float)(2.0 * VBAP_PI / 360.0);

/* Temporary geometry chain allocated only during layout construction. */
typedef struct ls_triplet_chain
{
    int ls_nos[3];
    float inv_mx[9];
    struct ls_triplet_chain *next;
} ls_triplet_chain;

/* Allocator and failure status shared by geometry helpers. */
typedef struct
{
    asig_allocator allocator;
    asig_status status;
} vbap_builder;

/* Forward declaration shared by original spreading variants. */
static void compute_gains(
    int ls_set_am,
    asig_vbap_set *sets,
    float *gains,
    int ls_amount,
    asig_vbap_cartesian cart_dir,
    int dim
);

/* Original any ls inside triplet calculation. */
static int any_ls_inside_triplet(int a, int b, int c, asig_vbap_speaker lss[ASIG_VBAP_MAX_SPEAKERS], int ls_amount)
{
    float invdet, tmp, invmx[9];
    asig_vbap_cartesian *lp1, *lp2, *lp3;
    int i, j, any_ls_inside, this_inside;

    lp1 = &(lss[a].coords);
    lp2 = &(lss[b].coords);
    lp3 = &(lss[c].coords);

    /* Matrix inversion. */
    invdet = 1.0 / (lp1->x * ((lp2->y * lp3->z) - (lp2->z * lp3->y))
                    - lp1->y * ((lp2->x * lp3->z) - (lp2->z * lp3->x))
                    + lp1->z * ((lp2->x * lp3->y) - (lp2->y * lp3->x)));

    invmx[0] = ((lp2->y * lp3->z) - (lp2->z * lp3->y)) * invdet;
    invmx[3] = ((lp1->y * lp3->z) - (lp1->z * lp3->y)) * -invdet;
    invmx[6] = ((lp1->y * lp2->z) - (lp1->z * lp2->y)) * invdet;
    invmx[1] = ((lp2->x * lp3->z) - (lp2->z * lp3->x)) * -invdet;
    invmx[4] = ((lp1->x * lp3->z) - (lp1->z * lp3->x)) * invdet;
    invmx[7] = ((lp1->x * lp2->z) - (lp1->z * lp2->x)) * -invdet;
    invmx[2] = ((lp2->x * lp3->y) - (lp2->y * lp3->x)) * invdet;
    invmx[5] = ((lp1->x * lp3->y) - (lp1->y * lp3->x)) * -invdet;
    invmx[8] = ((lp1->x * lp2->y) - (lp1->y * lp2->x)) * invdet;

    any_ls_inside = 0;

    for (i = 0; i < ls_amount; i++)
    {
        if (i != a && i != b && i != c)
        {
            this_inside = 1;

            for (j = 0; j < 3; j++)
            {
                tmp = lss[i].coords.x * invmx[0 + j * 3];
                tmp += lss[i].coords.y * invmx[1 + j * 3];
                tmp += lss[i].coords.z * invmx[2 + j * 3];

                if (tmp < -0.001)
                {
                    this_inside = 0;
                }
            }

            if (this_inside == 1)
            {
                any_ls_inside = 1;
            }
        }
    }

    return any_ls_inside;
}

/* Original free ls triplet chain calculation. */
static void free_ls_triplet_chain(vbap_builder *builder, ls_triplet_chain *ls_triplets)
{
    ls_triplet_chain *ptr = ls_triplets, *next = ls_triplets;

    while (ptr != NULL)
    {
        next = ptr->next;
        builder->allocator.free(builder->allocator.context, ptr);
        ptr = next;
    }
}

/* Original add ldsp triplet calculation. */
static void add_ldsp_triplet(
    vbap_builder *builder,
    int i,
    int j,
    int k,
    ls_triplet_chain **ls_triplets,
    asig_vbap_speaker lss[ASIG_VBAP_MAX_SPEAKERS]
)
{
    (void)lss;
    struct ls_triplet_chain *trip_ptr, *prev;
    trip_ptr = *ls_triplets;
    prev = NULL;

    while (trip_ptr != NULL)
    {
        prev = trip_ptr;
        trip_ptr = trip_ptr->next;
    }

    trip_ptr = (ls_triplet_chain *)builder->allocator.alloc(builder->allocator.context, sizeof(ls_triplet_chain));

    if (!trip_ptr)
    {

        builder->status = ASIG_OUT_OF_MEMORY;

        return;

    }

    if (prev == NULL)
    {
        *ls_triplets = trip_ptr;
    }
    else
    {
        prev->next = trip_ptr;
    }

    trip_ptr->next = NULL;
    trip_ptr->ls_nos[0] = i;
    trip_ptr->ls_nos[1] = j;
    trip_ptr->ls_nos[2] = k;
}

/* Original clip calculation. */
static float clip(float val, float min, float max)
{
    if (val < min)
    {
        return min;
    }
    else if (val > max)
    {
        return max;
    }
    else
    {
        return val;
    }
}

/* Original vec long length calculation. */
static float vec_long_length(asig_vbap_cartesian v1)
{

    return v1.x * v1.x + v1.y * v1.y + v1.z * v1.z;
}

/* Original vec length calculation. */
static float vec_length(asig_vbap_cartesian v1)
{

    return sqrtf(v1.x * v1.x + v1.y * v1.y + v1.z * v1.z);
}

/* Original vec mean calculation. */
static void vec_mean(asig_vbap_cartesian v1, asig_vbap_cartesian v2, asig_vbap_cartesian *v3)
{
    v3->x = (v1.x + v2.x) * 0.5;
    v3->y = (v1.y + v2.y) * 0.5;
    v3->z = (v1.z + v2.z) * 0.5;
}

/* Original vec prod calculation. */
static float vec_prod(asig_vbap_cartesian v1, asig_vbap_cartesian v2)
{

    return (v1.x * v2.x + v1.y * v2.y + v1.z * v2.z);
}

/* Original vec angle calculation. */
static float vec_angle(asig_vbap_cartesian v1, asig_vbap_cartesian v2)
{
    float inner;
    //inner = (vec_prod(v1, v2) / (vec_length(v1) * vec_length(v2)));
    inner = (vec_prod(v1, v2) / sqrtf(vec_long_length(v1) * vec_long_length(v2)));
    inner = clip(inner, -1.0, 1.0);

    return fabsf(acosf(inner));
}

/* Original cross prod calculation. */
static void cross_prod(asig_vbap_cartesian v1, asig_vbap_cartesian v2, asig_vbap_cartesian *res)
{
    float length;
    res->x = (v1.y * v2.z) - (v1.z * v2.y);
    res->y = (v1.z * v2.x) - (v1.x * v2.z);
    res->z = (v1.x * v2.y) - (v1.y * v2.x);
    length = vec_length(*res);
    res->x /= length;
    res->y /= length;
    res->z /= length;
}

/* Original vec angle to cart calculation. */
static void vec_angle_to_cart(asig_vbap_angular *from, asig_vbap_cartesian *to)
{
    float cele = cosf(from->ele * ang_to_rad);
    to->x = cosf(from->azi * ang_to_rad) * cele;
    to->y = sinf(from->azi * ang_to_rad) * cele;
    to->z = sinf(from->ele * ang_to_rad);
}

/* Original vec angles are on same ele calculation. */
static int vec_angles_are_on_same_ele(asig_vbap_angular v1, asig_vbap_angular v2)
{
    if (v1.ele > (v2.ele - 5) && v1.ele < (v2.ele + 5))
    {
        return 1;
    }
    else
    {
        return 0;
    }
}

/* Original vol p side lgth calculation. */
static float vol_p_side_lgth(int i, int j, int k, asig_vbap_speaker lss[ASIG_VBAP_MAX_SPEAKERS])
{
    int same_ele;
    float volper, lgth;
    asig_vbap_cartesian xprod;
    cross_prod(lss[i].coords, lss[j].coords, &xprod);
    volper = fabsf(vec_prod(xprod, lss[k].coords));
    lgth = (fabsf(vec_angle(lss[i].coords, lss[j].coords)) +
            fabsf(vec_angle(lss[i].coords, lss[k].coords)) +
            fabsf(vec_angle(lss[j].coords, lss[k].coords)));
    /* At least, two speakers should be on the same elevation plane.
       This fix wrong triplet in the Dome32Sub2UdeM template. */
    same_ele = vec_angles_are_on_same_ele(lss[i].angles, lss[j].angles) +
               vec_angles_are_on_same_ele(lss[i].angles, lss[k].angles) +
               vec_angles_are_on_same_ele(lss[j].angles, lss[k].angles);

    if (lgth > 0.00001 && same_ele > 0)
    {
        return volper / lgth;
    }
    else
    {
        return 0.0;
    }
}

/* Original lines intersect calculation. */
static int lines_intersect(int i, int j, int k, int l, asig_vbap_speaker lss[ASIG_VBAP_MAX_SPEAKERS])
{
    asig_vbap_cartesian v1, v2, v3, neg_v3;
    float dist_ij, dist_kl, dist_iv3, dist_jv3, dist_inv3, dist_jnv3;
    float dist_kv3, dist_lv3, dist_knv3, dist_lnv3;

    cross_prod(lss[i].coords, lss[j].coords, &v1);
    cross_prod(lss[k].coords, lss[l].coords, &v2);
    cross_prod(v1, v2, &v3);

    neg_v3.x = 0.0 - v3.x;
    neg_v3.y = 0.0 - v3.y;
    neg_v3.z = 0.0 - v3.z;

    dist_ij = (vec_angle(lss[i].coords, lss[j].coords));
    dist_kl = (vec_angle(lss[k].coords, lss[l].coords));
    dist_iv3 = (vec_angle(lss[i].coords, v3));
    dist_jv3 = (vec_angle(v3, lss[j].coords));
    dist_inv3 = (vec_angle(lss[i].coords, neg_v3));
    dist_jnv3 = (vec_angle(neg_v3, lss[j].coords));
    dist_kv3 = (vec_angle(lss[k].coords, v3));
    dist_lv3 = (vec_angle(v3, lss[l].coords));
    dist_knv3 = (vec_angle(lss[k].coords, neg_v3));
    dist_lnv3 = (vec_angle(neg_v3, lss[l].coords));

    /*One of loudspeakers is close to crossing point, don't do anything.*/
    if (fabsf(dist_iv3) <= 0.01 || fabsf(dist_jv3) <= 0.01 ||
            fabsf(dist_kv3) <= 0.01 || fabsf(dist_lv3) <= 0.01 ||
            fabsf(dist_inv3) <= 0.01 || fabsf(dist_jnv3) <= 0.01 ||
            fabsf(dist_knv3) <= 0.01 || fabsf(dist_lnv3) <= 0.01)
    {
        return (0);
    }

    if (((fabsf(dist_ij - (dist_iv3 + dist_jv3)) <= 0.01 ) &&
            (fabsf(dist_kl - (dist_kv3 + dist_lv3))  <= 0.01)) ||
            ((fabsf(dist_ij - (dist_inv3 + dist_jnv3)) <= 0.01)  &&
             (fabsf(dist_kl - (dist_knv3 + dist_lnv3)) <= 0.01 )))
    {
        return (1);
    }
    else
    {
        return (0);
    }
}

/* Original new spread dir calculation. */
static void new_spread_dir(
    asig_vbap_cartesian *spreaddir,
    asig_vbap_cartesian vscartdir,
    asig_vbap_cartesian spread_base,
    float azi,
    float spread
)
{
    float a, b, beta, gamma, power, sum;
    asig_vbap_angular tmp;

    sum = clip(vec_prod(vscartdir, spread_base), -1.0, 1.0);
    gamma = acosf(sum) / VBAP_PI * 180.0;

    if(fabsf(gamma) < 1)
    {
        tmp.azi = azi + 90.0;
        tmp.ele = 0.0;
        tmp.length = 1.0;
        vec_angle_to_cart(&tmp, &spread_base);
        sum = clip(vec_prod(vscartdir, spread_base), -1.0, 1.0);
        gamma = acosf(sum) / VBAP_PI * 180.0;
    }

    beta = 180.0 - gamma;
    b = sinf(spread * VBAP_PI / 180.0) / sinf(beta * VBAP_PI / 180.0);
    a = sinf((180.0 - spread - beta) * VBAP_PI / 180.0) /
        sinf(beta * VBAP_PI / 180.0);
    spreaddir->x = a * vscartdir.x + b * spread_base.x;
    spreaddir->y = a * vscartdir.y + b * spread_base.y;
    spreaddir->z = a * vscartdir.z + b * spread_base.z;

    power = sqrtf(vec_prod(*spreaddir, *spreaddir));
    spreaddir->x /= power;
    spreaddir->y /= power;
    spreaddir->z /= power;
}

/* Original new spread base calculation. */
static void new_spread_base(
    asig_vbap_cartesian spreaddir,
    asig_vbap_cartesian vscartdir,
    float spread,
    asig_vbap_cartesian *spread_base
)
{
    float d, power;

    d = cosf(spread / 180.0 * VBAP_PI);
    spread_base->x = spreaddir.x - d * vscartdir.x;
    spread_base->y = spreaddir.y - d * vscartdir.y;
    spread_base->z = spreaddir.z - d * vscartdir.z;
    power = sqrtf(vec_prod(*spread_base, *spread_base));
    spread_base->x /= power;
    spread_base->y /= power;
    spread_base->z /= power;
}

/* Original spreadit calculation. */
static void spreadit(float azi, float spread, asig_vbap *self)
{
    int j;
    asig_vbap_cartesian spreaddir[16];
    asig_vbap_cartesian spreadbase[16];
    int i, spreaddirnum = 16;
    int cnt = self->ls_am;
    float tmp_gains[ASIG_VBAP_MAX_SPEAKERS];

    for (i = 0; i < cnt; i++)
    {
        tmp_gains[i] = 0.0;
    }

    float sum = 0.0;

    /* four orthogonal dirs */
    new_spread_dir(&spreaddir[0], self->cart_dir, self->spread_base,
                   azi, spread);
    new_spread_base(spreaddir[0], self->cart_dir, spread,
                    &self->spread_base);
    cross_prod(self->spread_base, self->cart_dir, &spreadbase[1]);
    cross_prod(spreadbase[1], self->cart_dir, &spreadbase[2]);
    cross_prod(spreadbase[2], self->cart_dir, &spreadbase[3]);

    /* four between them */
    vec_mean(self->spread_base, spreadbase[1], &spreadbase[4]);
    vec_mean(spreadbase[1], spreadbase[2], &spreadbase[5]);
    vec_mean(spreadbase[2], spreadbase[3], &spreadbase[6]);
    vec_mean(spreadbase[3], self->spread_base, &spreadbase[7]);

    /* four at half spread angle */
    vec_mean(self->cart_dir, self->spread_base, &spreadbase[8]);
    vec_mean(self->cart_dir, spreadbase[1], &spreadbase[9]);
    vec_mean(self->cart_dir, spreadbase[2], &spreadbase[10]);
    vec_mean(self->cart_dir, spreadbase[3], &spreadbase[11]);

    /* four at quarter spread angle */
    vec_mean(self->cart_dir, spreadbase[8], &spreadbase[12]);
    vec_mean(self->cart_dir, spreadbase[9], &spreadbase[13]);
    vec_mean(self->cart_dir, spreadbase[10], &spreadbase[14]);
    vec_mean(self->cart_dir, spreadbase[11], &spreadbase[15]);

    for (i = 1; i < spreaddirnum; i++)
    {
        new_spread_dir(&spreaddir[i], self->cart_dir, spreadbase[i],
                       azi, spread);
        compute_gains(self->ls_set_am, self->ls_sets, tmp_gains, self->ls_am, spreaddir[i], self->dimension);

        for (j = 0; j < cnt; j++)
        {
            self->gains[j] += tmp_gains[j];
        }
    }

    if (spread > 70.0)
    {
        for (i = 0; i < cnt; i++)
        {
            self->gains[i] += (spread - 70.0) / 30.0 *
                              (spread - 70.0) / 30.0 * 20.0;
        }
    }

    for (i = 0; i < cnt; i++)
    {
        sum += (self->gains[i] * self->gains[i]);
    }

    sum = sqrtf(sum);
    if (!(sum > 0))
    {
        memset(self->gains, 0, (size_t)cnt * sizeof(float));
        return;
    }

    for (i = 0; i < cnt; i++)
    {
        self->gains[i] /= sum;
    }
}

/* Original spreadit azi ele calculation. */
static void spreadit_azi_ele(float azi, float ele, float sp_azi, float sp_ele, asig_vbap *self)
{
    (void)azi;
    (void)ele;
    int i, j, k, ind, num = 4, knum = 4;
    float azidev, eledev, newazi, newele, comp;
    asig_vbap_angular spreadang;
    asig_vbap_cartesian spreadcart;
    int cnt = self->ls_am;
    float tmp_gains[ASIG_VBAP_MAX_SPEAKERS];

    for (i = 0; i < cnt; i++)
    {
        tmp_gains[i] = 0.0;
    }

    float sum = 0.0;

    if (sp_azi < 0.0)
    {
        sp_azi = 0.0;
    }
    else if (sp_azi > 1.0)
    {
        sp_azi = 1.0;
    }

    if (sp_ele < 0.0)
    {
        sp_ele = 0.0;
    }
    else if (sp_ele > 1.0)
    {
        sp_ele = 1.0;
    }

    // If both sp_azi and sp_ele are active, we want to put a virtual source at
    // (azi, ele +/- eledev) and (azi +/- azidev, ele) locations.
    if (sp_azi > 0.0 && sp_ele > 0.0)
    {
        knum = 8;
    }
    else
    {
        knum = 4;
    }

    for (i = 0; i < num; i++)
    {
        comp = powf(10.0f, (i + 1) * -3.0f * 0.05f);
        azidev = (i + 1) * sp_azi * 45.0;
        eledev = (i + 1) * sp_ele * 22.5;

        for (k = 0; k < knum; k++)
        {
            if (k == 0)
            {
                newazi = self->ang_dir.azi + azidev;
                newele = self->ang_dir.ele + eledev;
            }
            else if (k == 1)
            {
                newazi = self->ang_dir.azi - azidev;
                newele = self->ang_dir.ele - eledev;
            }
            else if (k == 2)
            {
                newazi = self->ang_dir.azi + azidev;
                newele = self->ang_dir.ele - eledev;
            }
            else if (k == 3)
            {
                newazi = self->ang_dir.azi - azidev;
                newele = self->ang_dir.ele + eledev;
            }
            else if (k == 4)
            {
                newazi = self->ang_dir.azi;
                newele = self->ang_dir.ele + eledev;
            }
            else if (k == 5)
            {
                newazi = self->ang_dir.azi;
                newele = self->ang_dir.ele - eledev;
            }
            else if (k == 6)
            {
                newazi = self->ang_dir.azi + azidev;
                newele = self->ang_dir.ele;
            }
            else if (k == 7)
            {
                newazi = self->ang_dir.azi - azidev;
                newele = self->ang_dir.ele;
            }

            if (newazi > 180)
            {
                newazi -= 360;
            }
            else if (newazi < -180)
            {
                newazi += 360;
            }

            if (newele > 90)
            {
                newele = 90;
            }
            else if (newele < 0)
            {
                newele = 0;
            }

            spreadang.azi = newazi;
            spreadang.ele = newele;
            spreadang.length = 1.0;
            vec_angle_to_cart(&spreadang, &spreadcart);
            compute_gains(self->ls_set_am, self->ls_sets, tmp_gains, self->ls_am, spreadcart, self->dimension);

            for (j = 0; j < cnt; j++)
            {
                self->gains[j] += (tmp_gains[j] * comp);
            }
        }
    }

    if (sp_azi > 0.8 && sp_ele > 0.8)
    {
        comp = (sp_azi - 0.8) / 0.2 * (sp_ele - 0.8) / 0.2 * 10.0;

        for (i = 0; i < self->ls_out; i++)
        {
            self->gains[self->out_patches[i] - 1] += comp;
        }
    }

    for (i = 0; i < self->ls_out; i++)
    {
        ind = self->out_patches[i] - 1;
        sum += (self->gains[ind] * self->gains[ind]);
    }

    sum = sqrtf(sum);
    if (!(sum > 0))
    {
        memset(self->gains, 0, (size_t)cnt * sizeof(float));
        return;
    }

    for (i = 0; i < self->ls_out; i++)
    {
        ind = self->out_patches[i] - 1;
        self->gains[ind] /= sum;
    }
}

/* Original spreadit azi ele flip y z calculation. */
static void spreadit_azi_ele_flip_y_z(float azi, float ele, float sp_azi, float sp_ele, asig_vbap *self)
{
    (void)azi;
    (void)ele;
    int i, j, k, ind, num = 4, knum = 4;
    float azidev, eledev, newazi, newele, comp, tmp;
    asig_vbap_angular spreadang;
    asig_vbap_cartesian spreadcart;
    int cnt = self->ls_am;
    float tmp_gains[ASIG_VBAP_MAX_SPEAKERS];

    for (i = 0; i < cnt; i++)
    {
        tmp_gains[i] = 0.0;
    }

    float sum = 0.0;

    if (sp_azi < 0.0)
    {
        sp_azi = 0.0;
    }
    else if (sp_azi > 1.0)
    {
        sp_azi = 1.0;
    }

    if (sp_ele < 0.0)
    {
        sp_ele = 0.0;
    }
    else if (sp_ele > 1.0)
    {
        sp_ele = 1.0;
    }

    // If both sp_azi and sp_ele are active, we want to put a virtual source at
    // (azi, ele +/- eledev) and (azi +/- azidev, ele) locations.
    if (sp_azi > 0.0 && sp_ele > 0.0)
    {
        knum = 8;
    }
    else
    {
        knum = 4;
    }

    for (i = 0; i < num; i++)
    {
        comp = powf(10.0f, (i + 1) * -3.0f * 0.05f);
        azidev = (i + 1) * sp_azi * 45.0;
        eledev = (i + 1) * sp_ele * 22.5;

        for (k = 0; k < knum; k++)
        {
            if (k == 0)
            {
                newazi = self->ang_dir.azi + azidev;
                newele = self->ang_dir.ele + eledev;
            }
            else if (k == 1)
            {
                newazi = self->ang_dir.azi - azidev;
                newele = self->ang_dir.ele - eledev;
            }
            else if (k == 2)
            {
                newazi = self->ang_dir.azi + azidev;
                newele = self->ang_dir.ele - eledev;
            }
            else if (k == 3)
            {
                newazi = self->ang_dir.azi - azidev;
                newele = self->ang_dir.ele + eledev;
            }
            else if (k == 4)
            {
                newazi = self->ang_dir.azi;
                newele = self->ang_dir.ele + eledev;
            }
            else if (k == 5)
            {
                newazi = self->ang_dir.azi;
                newele = self->ang_dir.ele - eledev;
            }
            else if (k == 6)
            {
                newazi = self->ang_dir.azi + azidev;
                newele = self->ang_dir.ele;
            }
            else if (k == 7)
            {
                newazi = self->ang_dir.azi - azidev;
                newele = self->ang_dir.ele;
            }

            if (newazi > 180)
            {
                newazi -= 360;
            }
            else if (newazi < -180)
            {
                newazi += 360;
            }

            if (newele > 90)
            {
                newele = 90;
            }
            else if (newele < 0)
            {
                newele = 0;
            }

            spreadang.azi = newazi;
            spreadang.ele = newele;
            spreadang.length = 1.0;
            vec_angle_to_cart(&spreadang, &spreadcart);
            tmp = spreadcart.z;
            spreadcart.z = spreadcart.y;
            spreadcart.y = tmp;
            compute_gains(self->ls_set_am, self->ls_sets, tmp_gains, self->ls_am, spreadcart, self->dimension);

            for (j = 0; j < cnt; j++)
            {
                self->gains[j] += (tmp_gains[j] * comp);
            }
        }
    }

    if (sp_azi > 0.8 && sp_ele > 0.8)
    {
        comp = (sp_azi - 0.8) / 0.2 * (sp_ele - 0.8) / 0.2 * 10.0;

        for (i = 0; i < self->ls_out; i++)
        {
            self->gains[self->out_patches[i] - 1] += comp;
        }
    }

    for (i = 0; i < self->ls_out; i++)
    {
        ind = self->out_patches[i] - 1;
        sum += (self->gains[ind] * self->gains[ind]);
    }

    sum = sqrtf(sum);
    if (!(sum > 0))
    {
        memset(self->gains, 0, (size_t)cnt * sizeof(float));
        return;
    }

    for (i = 0; i < self->ls_out; i++)
    {
        ind = self->out_patches[i] - 1;
        self->gains[ind] /= sum;
    }
}

/* Original spreadit azi calculation. */
static void spreadit_azi(float azi, float sp_azi, asig_vbap *self)
{
    (void)azi;
    int i, j, k, num = 4;
    float azidev, newazi, comp;
    asig_vbap_angular spreadang;
    asig_vbap_cartesian spreadcart;
    int cnt = self->ls_am;
    float tmp_gains[ASIG_VBAP_MAX_SPEAKERS];

    for (i = 0; i < cnt; i++)
    {
        tmp_gains[i] = 0.0;
    }

    float sum = 0.0;

    if (sp_azi < 0.0)
    {
        sp_azi = 0.0;
    }
    else if (sp_azi > 1.0)
    {
        sp_azi = 1.0;
    }

    for (i = 0; i < num; i++)
    {
        comp = powf(10.0f, (i + 1) * -3.0f * 0.05f);
        azidev = (i + 1) * sp_azi * 45.0;

        for (k = 0; k < 2; k++)
        {
            if (k == 0)
            {
                newazi = self->ang_dir.azi + azidev;
            }
            else if (k == 1)
            {
                newazi = self->ang_dir.azi - azidev;
            }

            if (newazi > 180)
            {
                newazi -= 360;
            }
            else if (newazi < -180)
            {
                newazi += 360;
            }

            spreadang.azi = newazi;
            spreadang.ele = 0.0;
            spreadang.length = 1.0;
            vec_angle_to_cart(&spreadang, &spreadcart);
            compute_gains(self->ls_set_am, self->ls_sets, tmp_gains, self->ls_am, spreadcart, self->dimension);

            for (j = 0; j < cnt; j++)
            {
                self->gains[j] += (tmp_gains[j] * comp);
            }
        }
    }

    for (i = 0; i < cnt; i++)
    {
        sum += (self->gains[i] * self->gains[i]);
    }

    sum = sqrtf(sum);
    if (!(sum > 0))
    {
        memset(self->gains, 0, (size_t)cnt * sizeof(float));
        return;
    }

    for (i = 0; i < cnt; i++)
    {
        self->gains[i] /= sum;
    }
}

/* Original spreadit azi flip y z calculation. */
static void spreadit_azi_flip_y_z(float azi, float sp_azi, asig_vbap *self)
{
    (void)azi;
    int i, j, k, num = 4;
    float azidev, newazi, comp, tmp;
    asig_vbap_angular spreadang;
    asig_vbap_cartesian spreadcart;
    int cnt = self->ls_am;
    float tmp_gains[ASIG_VBAP_MAX_SPEAKERS];

    for (i = 0; i < cnt; i++)
    {
        tmp_gains[i] = 0.0;
    }

    float sum = 0.0;

    if (sp_azi < 0.0)
    {
        sp_azi = 0.0;
    }
    else if (sp_azi > 1.0)
    {
        sp_azi = 1.0;
    }

    for (i = 0; i < num; i++)
    {
        comp = powf(10.0f, (i + 1) * -3.0f * 0.05f);
        azidev = (i + 1) * sp_azi * 45.0;

        for (k = 0; k < 2; k++)
        {
            if (k == 0)
            {
                newazi = self->ang_dir.azi + azidev;
            }
            else if (k == 1)
            {
                newazi = self->ang_dir.azi - azidev;
            }

            if (newazi > 180)
            {
                newazi -= 360;
            }
            else if (newazi < -180)
            {
                newazi += 360;
            }

            spreadang.azi = newazi;
            spreadang.ele = 0.0;
            spreadang.length = 1.0;
            vec_angle_to_cart(&spreadang, &spreadcart);
            tmp = spreadcart.z;
            spreadcart.z = spreadcart.y;
            spreadcart.y = tmp;
            compute_gains(self->ls_set_am, self->ls_sets, tmp_gains, self->ls_am, spreadcart, self->dimension);

            for (j = 0; j < cnt; j++)
            {
                self->gains[j] += (tmp_gains[j] * comp);
            }
        }
    }

    for (i = 0; i < cnt; i++)
    {
        sum += (self->gains[i] * self->gains[i]);
    }

    sum = sqrtf(sum);
    if (!(sum > 0))
    {
        memset(self->gains, 0, (size_t)cnt * sizeof(float));
        return;
    }

    for (i = 0; i < cnt; i++)
    {
        self->gains[i] /= sum;
    }
}

/* Original sort 2D lss calculation. */
static void sort_2D_lss(
    asig_vbap_speaker lss[ASIG_VBAP_MAX_SPEAKERS],
    int sorted_lss[ASIG_VBAP_MAX_SPEAKERS],
    int ls_amount
)
{
    int i, j, index = 0;
    float tmp, tmp_azi;

    /* Transforming angles between -180 and 180. */
    for (i = 0; i < ls_amount; i++)
    {
        vec_angle_to_cart(&lss[i].angles, &lss[i].coords);
        lss[i].angles.azi = acosf(lss[i].coords.x);

        if (fabsf(lss[i].coords.y) <= 0.001)
        {
            tmp = 1.0;
        }
        else
        {
            tmp = lss[i].coords.y / fabsf(lss[i].coords.y);
        }

        lss[i].angles.azi *= tmp;
    }

    for (i = 0; i < ls_amount; i++)
    {
        tmp = 2000;

        for (j = 0 ; j < ls_amount; j++)
        {
            if (lss[j].angles.azi <= tmp)
            {
                tmp = lss[j].angles.azi;
                index = j;
            }
        }

        sorted_lss[i] = index;
        tmp_azi = lss[index].angles.azi;
        lss[index].angles.azi = (tmp_azi + 4000.0);
    }

    for (i = 0; i < ls_amount; i++)
    {
        tmp_azi = lss[i].angles.azi;
        lss[i].angles.azi = (tmp_azi - 4000.0);
    }
}

/* Original calc 2D inv tmatrix calculation. */
static int calc_2D_inv_tmatrix(float azi1, float azi2, float inv_mat[4])
{
    float x1, x2, x3, x4; /*x1 x3 */
    float det;
    x1 = cosf(azi1);
    x2 = sinf(azi1);
    x3 = cosf(azi2);
    x4 = sinf(azi2);
    det = (x1 * x4) - (x3 * x2);

    if (fabsf(det) <= 0.001)
    {
        inv_mat[0] = 0.0;
        inv_mat[1] = 0.0;
        inv_mat[2] = 0.0;
        inv_mat[3] = 0.0;
        return 0;
    }
    else
    {
        inv_mat[0] = x4 / det;
        inv_mat[1] = -x3 / det;
        inv_mat[2] = -x2 / det;
        inv_mat[3] = x1 / det;
        return 1;
    }
}

/* Original choose ls tuplets calculation. */
static void choose_ls_tuplets(
    vbap_builder *builder,
    asig_vbap_speaker lss[ASIG_VBAP_MAX_SPEAKERS],
    ls_triplet_chain **ls_triplets,
    int ls_amount
)
{
    int i, j;
    int sorted_lss[ASIG_VBAP_MAX_SPEAKERS];
    int exist[ASIG_VBAP_MAX_SPEAKERS];
    float inv_mat[ASIG_VBAP_MAX_SPEAKERS][4];
    struct ls_triplet_chain *prev, *tr_ptr = *ls_triplets;
    prev = NULL;

    for (i = 0; i < ASIG_VBAP_MAX_SPEAKERS; i++)
    {
        exist[i] = 0;
    }

    /* Sort loudspeakers according their azimuth angle. */
    sort_2D_lss(lss, sorted_lss, ls_amount);

    /* Adjacent loudspeakers are the loudspeaker pairs to be used. */
    for (i = 0; i < (ls_amount - 1); i++)
    {
        if ((lss[sorted_lss[i + 1]].angles.azi -
                lss[sorted_lss[i]].angles.azi) <= (VBAP_PI - 0.175f))
        {
            if (calc_2D_inv_tmatrix(lss[sorted_lss[i]].angles.azi,
                                    lss[sorted_lss[i + 1]].angles.azi,
                                    inv_mat[i]) != 0)
            {
                exist[i] = 1;
            }
        }
    }

    if (((VBAP_TWO_PI - lss[sorted_lss[ls_amount - 1]].angles.azi) +
            lss[sorted_lss[0]].angles.azi) <= (VBAP_PI - 0.175f))
    {
        if (calc_2D_inv_tmatrix(lss[sorted_lss[ls_amount - 1]].angles.azi,
                                lss[sorted_lss[0]].angles.azi,
                                inv_mat[ls_amount - 1]) != 0)
        {
            exist[ls_amount - 1] = 1;
        }
    }

    for (i = 0; i < ls_amount - 1; i++)
    {
        if(exist[i] == 1)
        {
            while (tr_ptr != NULL)
            {
                prev = tr_ptr;
                tr_ptr = tr_ptr->next;
            }

            tr_ptr = (struct ls_triplet_chain *)builder->allocator.alloc(
                builder->allocator.context,
                sizeof(struct ls_triplet_chain)
            );

            if (!tr_ptr)
            {

                builder->status = ASIG_OUT_OF_MEMORY;

                return;

            }

            if (prev == NULL)
            {
                *ls_triplets = tr_ptr;
            }
            else
            {
                prev->next = tr_ptr;
            }

            tr_ptr->next = NULL;
            tr_ptr->ls_nos[0] = sorted_lss[i] + 1;
            tr_ptr->ls_nos[1] = sorted_lss[i + 1] + 1;

            for (j = 0; j < 4; j++)
            {
                tr_ptr->inv_mx[j] = inv_mat[i][j];
            }
        }
    }

    if(exist[ls_amount - 1] == 1)
    {
        while (tr_ptr != NULL)
        {
            prev = tr_ptr;
            tr_ptr = tr_ptr->next;
        }

        tr_ptr = (struct ls_triplet_chain *)builder->allocator.alloc(
            builder->allocator.context,
            sizeof(struct ls_triplet_chain)
        );

        if (!tr_ptr)
        {

            builder->status = ASIG_OUT_OF_MEMORY;

            return;

        }

        if (prev == NULL)
        {
            *ls_triplets = tr_ptr;
        }
        else
        {
            prev->next = tr_ptr;
        }

        tr_ptr->next = NULL;
        tr_ptr->ls_nos[0] = sorted_lss[ls_amount - 1] + 1;
        tr_ptr->ls_nos[1] = sorted_lss[0] + 1;

        for (j = 0; j < 4; j++)
        {
            tr_ptr->inv_mx[j] = inv_mat[ls_amount - 1][j];
        }
    }
}

/* Original choose ls triplets calculation. */
static void choose_ls_triplets(
    vbap_builder *builder,
    asig_vbap_speaker lss[ASIG_VBAP_MAX_SPEAKERS],
    ls_triplet_chain **ls_triplets,
    int ls_amount
)
{
    int i, j, k, l, table_size;
    int connections[ASIG_VBAP_MAX_SPEAKERS][ASIG_VBAP_MAX_SPEAKERS] = {{0}};
    float distance_table[((ASIG_VBAP_MAX_SPEAKERS * (ASIG_VBAP_MAX_SPEAKERS - 1)) / 2)];
    int distance_table_i[((ASIG_VBAP_MAX_SPEAKERS * (ASIG_VBAP_MAX_SPEAKERS - 1)) / 2)];
    int distance_table_j[((ASIG_VBAP_MAX_SPEAKERS * (ASIG_VBAP_MAX_SPEAKERS - 1)) / 2)];
    float distance;
    ls_triplet_chain *trip_ptr, *prev, *tmp_ptr;

    for (i = 0; i < ls_amount; i++)
    {
        for (j = i + 1; j < ls_amount; j++)
        {
            for (k = j + 1; k < ls_amount; k++)
            {
                if (vol_p_side_lgth(i, j, k, lss) > VBAP_MIN_VOLUME)
                {
                    connections[i][j] = 1;
                    connections[j][i] = 1;
                    connections[i][k] = 1;
                    connections[k][i] = 1;
                    connections[j][k] = 1;
                    connections[k][j] = 1;
                    add_ldsp_triplet(builder, i, j, k, ls_triplets, lss);
                    if (builder->status != ASIG_OK)
                    {
                        return;
                    }
                }
                else
                {
                    connections[i][j] = 0;
                    connections[j][i] = 0;
                    connections[i][k] = 0;
                    connections[k][i] = 0;
                    connections[j][k] = 0;
                    connections[k][j] = 0;
                }
            }
        }
    }

    /* Calculate distancies between all lss and sorting them. */
    table_size = (((ls_amount - 1) * (ls_amount)) / 2);

    for (i = 0; i < table_size; i++)
    {
        distance_table[i] = 100000.0;
    }

    for (i = 0; i < ls_amount; i++)
    {
        for (j = (i + 1); j < ls_amount; j++)
        {
            if (connections[i][j] == 1)
            {
                distance = fabs(vec_angle(lss[i].coords, lss[j].coords));
                k = 0;

                while (distance_table[k] < distance)
                {
                    k++;
                }

                for (l = (table_size - 1); l > k ; l--)
                {
                    distance_table[l] = distance_table[l - 1];
                    distance_table_i[l] = distance_table_i[l - 1];
                    distance_table_j[l] = distance_table_j[l - 1];
                }

                distance_table[k] = distance;
                distance_table_i[k] = i;
                distance_table_j[k] = j;
            }
            else
            {
                table_size--;
            }
        }
    }

    /* Disconnecting connections which are crossing shorter ones,
     * starting from shortest one and removing all that cross it,
     * and proceeding to next shortest. */
    for (i = 0; i < (table_size); i++)
    {
        int fst_ls = distance_table_i[i];
        int sec_ls = distance_table_j[i];

        if (connections[fst_ls][sec_ls] == 1)
        {
            for (j = 0; j < ls_amount; j++)
            {
                for (k = j + 1; k < ls_amount; k++)
                {
                    if ((j != fst_ls) && (k != sec_ls) &&
                            (k != fst_ls) && (j != sec_ls))
                    {
                        if (lines_intersect(fst_ls, sec_ls, j, k, lss))
                        {
                            connections[j][k] = 0;
                            connections[k][j] = 0;
                        }
                    }
                }
            }
        }
    }

    /* Remove triangles which had crossing sides with
     * smaller triangles or include loudspeakers. */
    trip_ptr = *ls_triplets;
    prev = NULL;

    while (trip_ptr != NULL)
    {
        i = trip_ptr->ls_nos[0];
        j = trip_ptr->ls_nos[1];
        k = trip_ptr->ls_nos[2];

        if (connections[i][j] == 0 ||
                connections[i][k] == 0 ||
                connections[j][k] == 0 ||
                any_ls_inside_triplet(i, j, k, lss, ls_amount) == 1 )
        {
            if (prev != NULL)
            {
                prev->next = trip_ptr->next;
                tmp_ptr = trip_ptr;
                trip_ptr = trip_ptr->next;
                builder->allocator.free(builder->allocator.context, tmp_ptr);
            }
            else
            {
                *ls_triplets = trip_ptr->next;
                tmp_ptr = trip_ptr;
                trip_ptr = trip_ptr->next;
                builder->allocator.free(builder->allocator.context, tmp_ptr);
            }
        }
        else
        {
            prev = trip_ptr;
            trip_ptr = trip_ptr->next;
        }
    }
}

/* Original calculate 3x3 matrixes calculation. */
static int calculate_3x3_matrixes(
    ls_triplet_chain *ls_triplets,
    asig_vbap_speaker lss[ASIG_VBAP_MAX_SPEAKERS],
    int ls_amount
)
{
    (void)ls_amount;
    float invdet;
    asig_vbap_cartesian *lp1, *lp2, *lp3;
    float *invmx;
    ls_triplet_chain *tr_ptr = ls_triplets;

    if (tr_ptr == NULL)
    {
        return 0;
    }

    /* Calculations and self storage. */
    while(tr_ptr != NULL)
    {
        lp1 = &(lss[tr_ptr->ls_nos[0]].coords);
        lp2 = &(lss[tr_ptr->ls_nos[1]].coords);
        lp3 = &(lss[tr_ptr->ls_nos[2]].coords);

        /* Matrix inversion. */
        invmx = tr_ptr->inv_mx;
        invdet = 1.0 / (lp1->x * ((lp2->y * lp3->z) - (lp2->z * lp3->y))
                        - lp1->y * ((lp2->x * lp3->z) - (lp2->z * lp3->x))
                        + lp1->z * ((lp2->x * lp3->y) - (lp2->y * lp3->x)));

        invmx[0] = ((lp2->y * lp3->z) - (lp2->z * lp3->y)) * invdet;
        invmx[3] = ((lp1->y * lp3->z) - (lp1->z * lp3->y)) * -invdet;
        invmx[6] = ((lp1->y * lp2->z) - (lp1->z * lp2->y)) * invdet;
        invmx[1] = ((lp2->x * lp3->z) - (lp2->z * lp3->x)) * -invdet;
        invmx[4] = ((lp1->x * lp3->z) - (lp1->z * lp3->x)) * invdet;
        invmx[7] = ((lp1->x * lp2->z) - (lp1->z * lp2->x)) * -invdet;
        invmx[2] = ((lp2->x * lp3->y) - (lp2->y * lp3->x)) * invdet;
        invmx[5] = ((lp1->x * lp3->y) - (lp1->y * lp3->x)) * -invdet;
        invmx[8] = ((lp1->x * lp2->y) - (lp1->y * lp2->x)) * invdet;
        tr_ptr = tr_ptr->next;
    }

    return 1;
}

/* Original compute gains calculation. */
static void compute_gains(
    int ls_set_am,
    asig_vbap_set *sets,
    float *gains,
    int ls_amount,
    asig_vbap_cartesian cart_dir,
    int dim
)
{
    int i, j, k, tmp2;
    float vec[3], tmp;
    /* Direction of the virtual source in cartesian coordinates. */
    vec[0] = cart_dir.x;
    vec[1] = cart_dir.y;
    vec[2] = cart_dir.z;

    for (i = 0; i < ls_set_am; i++)
    {
        sets[i].set_gains[0] = 0.0;
        sets[i].set_gains[1] = 0.0;
        sets[i].set_gains[2] = 0.0;
        sets[i].smallest_wt  = 1000.0;
        sets[i].neg_g_am = 0;
    }

    for (i = 0; i < ls_set_am; i++)
    {
        for (j = 0; j < dim; j++)
        {
            for (k = 0; k < dim; k++)
            {
                sets[i].set_gains[j] += vec[k] * sets[i].inv_mx[((dim * j) + k)];
            }

            if (sets[i].smallest_wt > sets[i].set_gains[j])
            {
                sets[i].smallest_wt = sets[i].set_gains[j];
            }

            if (sets[i].set_gains[j] < -0.05)
            {
                sets[i].neg_g_am++;
            }
        }
    }

    j = 0;
    tmp = sets[0].smallest_wt;
    tmp2 = sets[0].neg_g_am;

    for (i = 1; i < ls_set_am; i++)
    {
        if (sets[i].neg_g_am < tmp2)
        {
            tmp = sets[i].smallest_wt;
            tmp2 = sets[i].neg_g_am;
            j = i;
        }
        else if (sets[i].neg_g_am == tmp2)
        {
            if (sets[i].smallest_wt > tmp)
            {
                tmp = sets[i].smallest_wt;
                tmp2 = sets[i].neg_g_am;
                j = i;
            }
        }
    }

    if (sets[j].set_gains[0] <= 0.0 &&
            sets[j].set_gains[1] <= 0.0 &&
            sets[j].set_gains[2] <= 0.0)
    {

        sets[j].set_gains[0] = 1.0;
        sets[j].set_gains[1] = 1.0;
        sets[j].set_gains[2] = 1.0;
    }

    memset(gains, 0, ls_amount * sizeof(float));

    gains[sets[j].ls_nos[0] - 1] = sets[j].set_gains[0];
    gains[sets[j].ls_nos[1] - 1] = sets[j].set_gains[1];

    if (dim == 3)
    {
        gains[sets[j].ls_nos[2] - 1] = sets[j].set_gains[2];
    }

    for (i = 0; i < ls_amount; i++)
    {
        if (gains[i] < 0.0)
        {
            gains[i] = 0.0;
        }
    }
}

void asig_vbap_compute(asig_vbap *self, float azimuth, float elevation, float spread)
{
    azimuth = isfinite(azimuth) ? azimuth : 0;
    elevation = isfinite(elevation) ? elevation : 0;
    spread = isfinite(spread) ? clip(spread, 0, 100) : 0;

    int i;
    self->ang_dir.azi = azimuth;
    self->ang_dir.ele = elevation;
    self->ang_dir.length = 1.0;
    vec_angle_to_cart(&self->ang_dir, &self->cart_dir);
    self->spread_base.x = self->cart_dir.x;
    self->spread_base.y = self->cart_dir.y;
    self->spread_base.z = self->cart_dir.z;

    for (i = 0; i < self->ls_am; i++)
    {
        self->gains[i] = 0.0;
    }

    compute_gains(self->ls_set_am, self->ls_sets, self->gains, self->ls_am, self->cart_dir, self->dimension);

    if (spread > 0)
    {
        spreadit(azimuth, spread, self);
    }
}

void asig_vbap_compute_spans(asig_vbap *self, float azimuth, float elevation, float azimuth_span, float elevation_span)
{
    azimuth = isfinite(azimuth) ? azimuth : 0;
    elevation = isfinite(elevation) ? elevation : 0;
    azimuth_span = isfinite(azimuth_span) ? clip(azimuth_span, 0, 1) : 0;
    elevation_span = isfinite(elevation_span) ? clip(elevation_span, 0, 1) : 0;

    int i;
    self->ang_dir.azi = azimuth;
    self->ang_dir.ele = elevation;
    self->ang_dir.length = 1.0;
    vec_angle_to_cart(&self->ang_dir, &self->cart_dir);

    for (i = 0; i < self->ls_am; i++)
    {
        self->gains[i] = 0.0;
    }

    compute_gains(self->ls_set_am, self->ls_sets, self->gains, self->ls_am, self->cart_dir, self->dimension);

    if (self->dimension == 3)
    {
        if (azimuth_span > 0 || elevation_span > 0)
        {
            spreadit_azi_ele(azimuth, elevation, azimuth_span, elevation_span, self);
        }
    }
    else
    {
        if (azimuth_span > 0)
        {
            spreadit_azi(azimuth, azimuth_span, self);
        }
    }
}

void asig_vbap_compute_flipped(asig_vbap *self, float azimuth, float elevation, float spread)
{
    azimuth = isfinite(azimuth) ? azimuth : 0;
    elevation = isfinite(elevation) ? elevation : 0;
    spread = isfinite(spread) ? clip(spread, 0, 100) : 0;

    int i;
    float tmp;
    self->ang_dir.azi = azimuth;
    self->ang_dir.ele = elevation;
    self->ang_dir.length = 1.0;
    vec_angle_to_cart(&self->ang_dir, &self->cart_dir);
    tmp = self->cart_dir.z;
    self->cart_dir.z = self->cart_dir.y;
    self->cart_dir.y = tmp;
    self->spread_base.x = self->cart_dir.x;
    self->spread_base.y = self->cart_dir.y;
    self->spread_base.z = self->cart_dir.z;

    for (i = 0; i < self->ls_am; i++)
    {
        self->gains[i] = 0.0;
    }

    compute_gains(self->ls_set_am, self->ls_sets, self->gains, self->ls_am, self->cart_dir, self->dimension);

    if (spread > 0)
    {
        spreadit(azimuth, spread, self);
    }
}

void asig_vbap_compute_spans_flipped(
    asig_vbap *self,
    float azimuth,
    float elevation,
    float azimuth_span,
    float elevation_span
)
{
    azimuth = isfinite(azimuth) ? azimuth : 0;
    elevation = isfinite(elevation) ? elevation : 0;
    azimuth_span = isfinite(azimuth_span) ? clip(azimuth_span, 0, 1) : 0;
    elevation_span = isfinite(elevation_span) ? clip(elevation_span, 0, 1) : 0;

    int i;
    float tmp;
    self->ang_dir.azi = azimuth;
    self->ang_dir.ele = elevation;
    self->ang_dir.length = 1.0;
    vec_angle_to_cart(&self->ang_dir, &self->cart_dir);
    tmp = self->cart_dir.z;
    self->cart_dir.z = self->cart_dir.y;
    self->cart_dir.y = tmp;

    for (i = 0; i < self->ls_am; i++)
    {
        self->gains[i] = 0.0;
    }

    compute_gains(self->ls_set_am, self->ls_sets, self->gains, self->ls_am, self->cart_dir, self->dimension);

    if (self->dimension == 3)
    {
        if (azimuth_span > 0 || elevation_span > 0)
        {
            spreadit_azi_ele_flip_y_z(azimuth, elevation, azimuth_span, elevation_span, self);
        }
    }
    else
    {
        if (azimuth_span > 0)
        {
            spreadit_azi_flip_y_z(azimuth, azimuth_span, self);
        }
    }
}

/* Initialize prepared state while allowing the source matrices to be borrowed only for this call. */
asig_status asig_vbap_init_prepared(
    asig_vbap *self,
    int dimension,
    int output_count,
    const asig_vbap_set *sets,
    size_t count,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || !sets || !count || count > INT_MAX ||
        count > SIZE_MAX / sizeof(*sets) || (dimension != 2 && dimension != 3) ||
        output_count < dimension || output_count > ASIG_VBAP_MAX_SPEAKERS)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        for (int j = 0; j < dimension; j++)
        {
            if (sets[i].ls_nos[j] < 1 || sets[i].ls_nos[j] > output_count)
            {
                return ASIG_INVALID_ARGUMENT;
            }
        }

        for (int j = 0; j < dimension; j++)
        {
            for (int k = 0; k < j; k++)
            {
                if (sets[i].ls_nos[j] == sets[i].ls_nos[k])
                {
                    return ASIG_INVALID_ARGUMENT;
                }
            }
        }

        for (int j = 0; j < dimension * dimension; j++)
        {
            if (!isfinite(sets[i].inv_mx[j]))
            {
                return ASIG_INVALID_ARGUMENT;
            }
        }
    }

    self->allocator = selected;
    self->ls_sets = self->triplets;
    if (count > 8)
    {
        self->owned_sets = selected.alloc(selected.context, count * sizeof(*sets));
        if (!self->owned_sets)
        {
            memset(self, 0, sizeof(*self));
            return ASIG_OUT_OF_MEMORY;
        }

        self->ls_sets = self->owned_sets;
    }

    memcpy(self->ls_sets, sets, count * sizeof(*sets));
    for (size_t i = 0; i < count; i++)
    {
        if (dimension == 2)
        {
            self->ls_sets[i].ls_nos[2] = 0;
        }
    }

    self->dimension = dimension;
    self->ls_am = self->ls_out = output_count;
    self->ls_set_am = (int)count;
    for (int i = 0; i < output_count; i++)
    {
        self->out_patches[i] = i + 1;
    }

    return ASIG_OK;
}

asig_status asig_vbap_init(
    asig_vbap *self,
    int dimension,
    int count,
    const float *azimuth,
    const float *elevation,
    const int (*triplets)[3],
    size_t triplet_count,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_allocator_is_valid(&selected) || (dimension != 2 && dimension != 3) ||
        count < dimension || count > ASIG_VBAP_MAX_SPEAKERS || !azimuth ||
        (triplets && (!triplet_count || triplet_count > INT_MAX || dimension != 3)) || (!triplets && triplet_count))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_vbap_speaker speakers[ASIG_VBAP_MAX_SPEAKERS];
    memset(speakers, 0, sizeof(speakers));
    for (int i = 0; i < count; i++)
    {
        if (!isfinite(azimuth[i]) || (elevation && !isfinite(elevation[i])))
        {
            return ASIG_INVALID_ARGUMENT;
        }

        speakers[i].angles.azi = azimuth[i];
        speakers[i].angles.ele = elevation ? elevation[i] : 0;
        speakers[i].angles.length = 1;
        vec_angle_to_cart(&speakers[i].angles, &speakers[i].coords);
    }

    vbap_builder builder = {selected, ASIG_OK};
    ls_triplet_chain *chain = NULL;
    if (triplets)
    {
        for (size_t i = 0; i < triplet_count; i++)
        {
            const int *row = triplets[i];
            if (row[0] < 0 || row[0] >= count || row[1] < 0 || row[1] >= count ||
                row[2] < 0 || row[2] >= count || row[0] == row[1] || row[0] == row[2] || row[1] == row[2])
            {
                builder.status = ASIG_INVALID_ARGUMENT;
                break;
            }

            add_ldsp_triplet(&builder, row[0], row[1], row[2], &chain, speakers);
            if (builder.status != ASIG_OK)
            {
                break;
            }
        }
    }
    else if (dimension == 3)
    {
        choose_ls_triplets(&builder, speakers, &chain, count);
    }
    else
    {
        choose_ls_tuplets(&builder, speakers, &chain, count);
    }

    if (builder.status == ASIG_OK && (!chain ||
        (dimension == 3 && !calculate_3x3_matrixes(chain, speakers, count))))
    {
        builder.status = ASIG_INVALID_ARGUMENT;
    }

    size_t set_count = 0;
    for (ls_triplet_chain *node = chain; node; node = node->next)
    {
        set_count++;
    }

    asig_vbap_set *sets = NULL;
    if (builder.status == ASIG_OK)
    {
        if (set_count > INT_MAX || set_count > SIZE_MAX / sizeof(*sets))
        {
            builder.status = ASIG_INVALID_ARGUMENT;
        }
        else
        {
            sets = selected.alloc(selected.context, set_count * sizeof(*sets));
            if (!sets)
            {
                builder.status = ASIG_OUT_OF_MEMORY;
            }
        }
    }

    if (builder.status == ASIG_OK)
    {
        memset(sets, 0, set_count * sizeof(*sets));
        size_t i = 0;
        for (ls_triplet_chain *node = chain; node; node = node->next, i++)
        {
            for (int j = 0; j < dimension; j++)
            {
                sets[i].ls_nos[j] = node->ls_nos[j] + (dimension == 3 ? 1 : 0);
            }

            memcpy(sets[i].inv_mx, node->inv_mx, (size_t)dimension * dimension * sizeof(float));
        }

        builder.status = asig_vbap_init_prepared(self, dimension, count, sets, set_count, &selected);
    }

    selected.free(selected.context, sets);
    free_ls_triplet_chain(&builder, chain);

    return builder.status;
}

asig_status asig_vbap_init_from_file(asig_vbap *self, const char *filename, const asig_allocator *allocator)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!filename || !asig_allocator_is_valid(&selected))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    FILE *file = fopen(filename, "r");
    if (!file)
    {
        return ASIG_IO_ERROR;
    }

    char line[10000], *end;
    asig_status status = ASIG_MALFORMED_FILE;
    float azimuth[ASIG_VBAP_MAX_SPEAKERS], elevation[ASIG_VBAP_MAX_SPEAKERS];
    if (!fgets(line, sizeof(line), file))
    {
        fclose(file);
        return status;
    }

    errno = 0;
    long count = strtol(line, &end, 10);
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')
    {
        end++;
    }

    if (end == line || *end || errno == ERANGE || count < 3 || count > ASIG_VBAP_MAX_SPEAKERS)
    {
        fclose(file);
        return status;
    }

    for (int i = 0; i < count; i++)
    {
        if (!fgets(line, sizeof(line), file) || sscanf(line, "%f %f", &azimuth[i], &elevation[i]) != 2)
        {
            fclose(file);
            return status;
        }
    }

    status = asig_vbap_init(self, 3, (int)count, azimuth, elevation, NULL, 0, &selected);
    fclose(file);

    return status;
}

asig_status asig_vbap_clone(asig_vbap *self, const asig_vbap *source, const asig_allocator *allocator)
{
    if (!self || !source || self == source)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_vbap_init_prepared(
        self,
        source->dimension,
        source->ls_am,
        source->ls_sets,
        (size_t)source->ls_set_am,
        allocator
    );
    if (status == ASIG_OK)
    {
        self->ls_out = source->ls_out;
        memcpy(self->out_patches, source->out_patches, sizeof(self->out_patches));
        memcpy(self->gains, source->gains, sizeof(self->gains));
        memcpy(self->y, source->y, sizeof(self->y));
        self->ang_dir = source->ang_dir;
        self->cart_dir = source->cart_dir;
        self->spread_base = source->spread_base;
    }

    return status;
}

asig_status asig_vbap_map_outputs(asig_vbap *self, const int *patches, int output_count)
{
    if (!self || !self->ls_sets || !patches || output_count < 1 || output_count > ASIG_VBAP_MAX_SPEAKERS)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (int i = 0; i < self->ls_out; i++)
    {
        if (self->out_patches[i] != i + 1 || patches[i] < 1 || patches[i] > output_count)
        {
            return ASIG_INVALID_ARGUMENT;
        }

        for (int j = 0; j < i; j++)
        {
            if (patches[i] == patches[j])
            {
                return ASIG_INVALID_ARGUMENT;
            }
        }
    }

    for (int i = 0; i < self->ls_set_am; i++)
    {
        for (int j = 0; j < self->dimension; j++)
        {
            self->ls_sets[i].ls_nos[j] = patches[self->ls_sets[i].ls_nos[j] - 1];
        }
    }

    memcpy(self->out_patches, patches, (size_t)self->ls_out * sizeof(*patches));
    self->ls_am = output_count;
    memset(self->gains, 0, sizeof(self->gains));
    memset(self->y, 0, sizeof(self->y));

    return ASIG_OK;
}

asig_status asig_vbap_get_triplets(const asig_vbap *self, int (*triplets)[3], size_t capacity)
{
    if (!self || !self->ls_sets || !triplets || capacity < (size_t)self->ls_set_am)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (int i = 0; i < self->ls_set_am; i++)
    {
        memcpy(triplets[i], self->ls_sets[i].ls_nos, 3 * sizeof(int));
    }

    return ASIG_OK;
}

void asig_vbap_destroy(asig_vbap *self)
{
    if (!self)
    {
        return;
    }

    if (self->owned_sets)
    {
        self->allocator.free(self->allocator.context, self->owned_sets);
    }

    memset(self, 0, sizeof(*self));
}
