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

#include "interpolation.h"
#include "../asig/src/interpolation.h"

/* Forward legacy signed indices only after checking their range. */
MYFLT nointerp(MYFLT *buf, T_SIZE_T index, MYFLT frac, T_SIZE_T size)
{
    if (index < 0 || size <= 0)
    {
        return 0;
    }

    return asig_interpolate_nointerp(buf, (size_t)index, frac, (size_t)size);
}

/* Forward legacy signed indices only after checking their range. */
MYFLT linear(MYFLT *buf, T_SIZE_T index, MYFLT frac, T_SIZE_T size)
{
    if (index < 0 || size <= 0)
    {
        return 0;
    }

    return asig_interpolate_linear(buf, (size_t)index, frac, (size_t)size);
}

/* Forward legacy signed indices only after checking their range. */
MYFLT cosine(MYFLT *buf, T_SIZE_T index, MYFLT frac, T_SIZE_T size)
{
    if (index < 0 || size <= 0)
    {
        return 0;
    }

    return asig_interpolate_cosine(buf, (size_t)index, frac, (size_t)size);
}

/* Forward legacy signed indices only after checking their range. */
MYFLT cubic(MYFLT *buf, T_SIZE_T index, MYFLT frac, T_SIZE_T size)
{
    if (index < 0 || size <= 0)
    {
        return 0;
    }

    return asig_interpolate_cubic(buf, (size_t)index, frac, (size_t)size);
}
