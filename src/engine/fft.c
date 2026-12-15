/**************************************************************************
 * Copyright 2009-2015 Olivier Belanger                                   *
 *                                                                        *
 * This file is part of pyo, a python module to help digital signal       *
 * processing script creation.                                            *
 *                                                                        *
 * pyo is free software: you can redistribute it and/or modify            *
 * it under the terms of the GNU Lesser General Public License as         *
 * published by the Free Software Foundation, either version 3 of the     *
 * License, or (at your option) any later version.                        *
 *                                                                        *
 * pyo is distributed in the hope that it will be useful,                 *
 * but WITHOUT ANY WARRANTY; without even the implied warranty of         *
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the          *
 * GNU Lesser General Public License for more details.                    *
 *                                                                        *
 * You should have received a copy of the GNU Lesser General Public       *
 * License along with pyo.  If not, see <http://www.gnu.org/licenses/>.   *
 *************************************************************************/
/******************************************************
**                   FFT library
**
**  (one-dimensional complex and real FFTs for array
**  lengths of 2^n)
**
**  Author: Toth Laszlo (tothl@inf.u-szeged.hu)
**
**  Research Group on Artificial Intelligence
**  H-6720 Szeged, Aradi vertanuk tere 1, Hungary
**
**  Last modified: 97.05.29
**
**  Modified by belangeo 2011.05.25
**    - Added twiddle factors lookup table (radix-2)
**    - Added twiddle factors 2d lookup table (split-radix)
**
**  Original file can be found on musicdsp.org :
**  http://www.musicdsp.org/archive.php?classid=2#79
****************************************************** */
#include "fft.h"
#include "fft_kernel.h"
#include "pyomodule.h"
#include <math.h>

void fft_compute_split_twiddle(MYFLT **twiddle, int size)
{
    asig_fft_compute_twiddle(twiddle, size);
}

void fft_compute_radix2_twiddle(MYFLT *twiddle, int size)
{
    /* pre-compute radix-2 twiddle factors in one array of length n */
    /* re[0], re[1], ..., re[n/2-1], im[0], im[1], ..., im[n/2-1] */
    int i;
    int hsize = size / 2;

    for (i = 0; i < hsize; i++)
    {
        twiddle[i] = MYCOS(TWOPI / hsize * i);
        twiddle[hsize + i] = MYSIN(TWOPI / hsize * i);
    }

}
/****************************************************************
** Sorensen in-place split-radix FFT for real values
** data: array of doubles:
** re(0),re(1),re(2),...,re(size-1)
**
** output:
** re(0),re(1),re(2),...,re(size/2),im(size/2-1),...,im(1)
** normalized by array length
**
** Source:
** Sorensen et al: Real-Valued Fast Fourier Transform Algorithms,
** IEEE Trans. ASSP, ASSP-35, No. 6, June 1987
**************************************************************** */
void realfft_split(MYFLT *data, MYFLT *outdata, int size, MYFLT **twiddle)
{
    asig_fft_forward(data, outdata, size, twiddle);
}

/*******************************************************************
** Sorensen in-place inverse split-radix FFT for real values
** data: array of doubles:
** re(0),re(1),re(2),...,re(size/2),im(size/2-1),...,im(1)
**
** output:
** re(0),re(1),re(2),...,re(size-1)
** NOT normalized by array length
**
** Source:
** Sorensen et al: Real-Valued Fast Fourier Transform Algorithms,
** IEEE Trans. ASSP, ASSP-35, No. 6, June 1987
****************************************************************** */

void irealfft_split(MYFLT *data, MYFLT *outdata, int size, MYFLT **twiddle)
{
    asig_fft_inverse(data, outdata, size, twiddle);
}

/* *****************************************************
** Decimation-in-freq radix-2 in-place butterfly
** data: array of doubles:
** re(0),im(0),re(1),im(1),...,re(size-1),im(size-1)
** it means that size=array_length/2 !!
**
** suggested use:
** intput in normal order
** output in bit-reversed order
**
** Source: Rabiner-Gold: Theory and Application of DSP,
** Prentice Hall,1978
******************************************************* */
void dif_butterfly(MYFLT *data, int size, MYFLT *twiddle)
{

    int angle, astep, dl;
    MYFLT xr, yr, xi, yi, wr, wi, dr, di;
    MYFLT *l1, *l2, *end, *ol2;

    astep = 1;
    end = data + size + size;

    for (dl = size; dl > 1; dl >>= 1, astep += astep)
    {
        l1 = data;
        l2 = data + dl;

        for (; l2 < end; l1 = l2, l2 = l2 + dl)
        {
            ol2 = l2;

            for (angle = 0; l1 < ol2; l1 += 2, l2 += 2)
            {
                wr = twiddle[angle];
                wi = -twiddle[size + angle]; /* size here is half the FFT size */
                xr = *l1 + *l2;
                xi = *(l1 + 1) + *(l2 + 1);
                dr = *l1 - *l2;
                di = *(l1 + 1) - *(l2 + 1);
                yr = dr * wr - di * wi;
                yi = dr * wi + di * wr;
                *(l1) = xr;
                *(l1 + 1) = xi;
                *(l2) = yr;
                *(l2 + 1) = yi;
                angle += astep;
            }
        }
    }
}

/* *****************************************************
** Decimation-in-time radix-2 in-place inverse butterfly
** data: array of doubles:
** re(0),im(0),re(1),im(1),...,re(size-1),im(size-1)
** it means that size=array_length/2 !!
**
** suggested use:
** intput in bit-reversed order
** output in normal order
**
** Source: Rabiner-Gold: Theory and Application of DSP,
** Prentice Hall,1978
******************************************************* */
void inverse_dit_butterfly(MYFLT *data, int size, MYFLT *twiddle)
{

    int angle, astep, dl;
    MYFLT xr, yr, xi, yi, wr, wi, dr, di;
    MYFLT *l1, *l2, *end, *ol2;

    astep = size >> 1;
    end = data + size + size;

    for (dl = 2; astep > 0; dl += dl, astep >>= 1)
    {
        l1 = data;
        l2 = data + dl;

        for (; l2 < end; l1 = l2, l2 = l2 + dl)
        {
            ol2 = l2;

            for (angle = 0; l1 < ol2; l1 += 2, l2 += 2)
            {
                wr = twiddle[angle];
                wi = twiddle[size + angle]; /* size here is half the FFT size */
                xr = *l1;
                xi = *(l1 + 1);
                yr = *l2;
                yi = *(l2 + 1);
                dr = yr * wr - yi * wi;
                di = yr * wi + yi * wr;
                *(l1) = xr + dr;
                *(l1 + 1) = xi + di;
                *(l2) = xr - dr;
                *(l2 + 1) = xi - di;
                angle += astep;
            }
        }
    }
}

/* *****************************************************
** data shuffling into bit-reversed order
** data: array of doubles:
** re(0),im(0),re(1),im(1),...,re(size-1),im(size-1)
** it means that size=array_length/2 !!
**
** Source: Rabiner-Gold: Theory and Application of DSP,
** Prentice Hall,1978
******************************************************* */
void unshuffle(MYFLT *data, int size)
{

    int i, j, k, l, m;
    MYFLT re, im;

    l = size - 1;
    m = size >> 1;

    for (i = 0, j = 0; i < l ; i++)
    {
        if (i < j)
        {
            re = data[j + j];
            im = data[j + j + 1];
            data[j + j] = data[i + i];
            data[j + j + 1] = data[i + i + 1];
            data[i + i] = re;
            data[i + i + 1] = im;
        }

        k = m;

        while (k <= j)
        {
            j -= k;
            k >>= 1;
        }

        j += k;
    }
}

/* *****************************************************
** used by realfft
** parameters as above
**
** Source: Brigham: The Fast Fourier Transform
** Prentice Hall, ?
***************************************************** */
void realize(MYFLT *data, int size)
{

    MYFLT xr, yr, xi, yi, wr, wi, dr, di, ang, astep;
    MYFLT *l1, *l2;

    l1 = data;
    l2 = data + size + size - 2;
    xr = *l1;
    xi = *(l1 + 1);
    *l1 = xr + xi;
    *(l1 + 1) = xr - xi;
    l1 += 2;
    astep = PI / size;

    for (ang = astep; l1 <= l2; l1 += 2, l2 -= 2, ang += astep)
    {
        xr = (*l1 + *l2) / 2;
        yi = (-(*l1) + (*l2)) / 2;
        yr = (*(l1 + 1) + * (l2 + 1)) / 2;
        xi = (*(l1 + 1) - * (l2 + 1)) / 2;
        wr = cos(ang);
        wi = -sin(ang);
        dr = yr * wr - yi * wi;
        di = yr * wi + yi * wr;
        *l1 = xr + dr;
        *(l1 + 1) = xi + di;
        *l2 = xr - dr;
        *(l2 + 1) = -xi + di;
    }
}

/* *****************************************************
** used by inverse realfft
** parameters as above
**
** Source: Brigham: The Fast Fourier Transform
** Prentice Hall, ?
****************************************************** */
void unrealize(MYFLT *data, int size)
{

    MYFLT xr, yr, xi, yi, wr, wi, dr, di, ang, astep;
    MYFLT *l1, *l2;

    l1 = data;
    l2 = data + size + size - 2;
    xr = (*l1) / 2;
    xi = (*(l1 + 1)) / 2;
    *l1 = xr + xi;
    *(l1 + 1) = xr - xi;
    l1 += 2;
    astep = PI / size;

    for (ang = astep; l1 <= l2; l1 += 2, l2 -= 2, ang += astep)
    {
        xr = (*l1 + *l2) / 2;
        yi = -(-(*l1) + (*l2)) / 2;
        yr = (*(l1 + 1) + * (l2 + 1)) / 2;
        xi = (*(l1 + 1) - * (l2 + 1)) / 2;
        wr = cos(ang);
        wi = -sin(ang);
        dr = yr * wr - yi * wi;
        di = yr * wi + yi * wr;
        *l2 = xr + dr;
        *(l1 + 1) = xi + di;
        *l1 = xr - dr;
        *(l2 + 1) = -xi + di;
    }
}

/* *****************************************************
** in-place Radix-2 FFT for real values
** (by the so-called "packing method")
** data: array of doubles:
** re(0),re(1),re(2),...,re(size-1)
**
** output:
** re(0),re(size/2),re(1),im(1),re(2),im(2),...,re(size/2-1),im(size/2-1)
** normalized by array length
**
** Source: see the routines it calls ...
******************************************************* */
void realfft_packed(MYFLT *data, MYFLT *outdata, int size, MYFLT *twiddle)
{

    int i;

    size >>= 1;
    dif_butterfly(data, size, twiddle);
    unshuffle(data, size);
    realize(data, size);

    size <<= 1;

    for (i = 0; i < size; i++)
        outdata[i] = data[i] / size;
}

/* *****************************************************
** in-place Radix-2 inverse FFT for real values
** (by the so-called "packing method")
** data: array of doubles:
** re(0),re(size/2),re(1),im(1),re(2),im(2),...,re(size/2-1),im(size/2-1)
**
** output:
** re(0),re(1),re(2),...,re(size-1)
** NOT normalized by array length
**
** Source: see the routines it calls ...
******************************************************* */
void irealfft_packed(MYFLT *data, MYFLT *outdata, int size, MYFLT *twiddle)
{

    int i;

    size >>= 1;
    unrealize(data, size);
    unshuffle(data, size);
    inverse_dit_butterfly(data, size, twiddle);

    size <<= 1;

    for (i = 0; i < size; i++)
        outdata[i] = data[i] * 2;
}
