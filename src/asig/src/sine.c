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

#include "sine.h"

#include <math.h>
#include <string.h>

/* Sine lookup table with a wrap sample for linear interpolation. */
static const asig_sample SINE_ARRAY[513] = {
    0.0, (asig_sample)0.012271538285719925, (asig_sample)0.024541228522912288, (asig_sample)0.036807222941358832,
    (asig_sample)0.049067674327418015, (asig_sample)0.061320736302208578, (asig_sample)0.073564563599667426,
    (asig_sample)0.085797312344439894, (asig_sample)0.098017140329560604, (asig_sample)0.11022220729388306,
    (asig_sample)0.1224106751992162, (asig_sample)0.13458070850712617, (asig_sample)0.14673047445536175,
    (asig_sample)0.15885814333386145, (asig_sample)0.17096188876030122, (asig_sample)0.18303988795514095,
    (asig_sample)0.19509032201612825, (asig_sample)0.20711137619221856, (asig_sample)0.2191012401568698,
    (asig_sample)0.23105810828067111, (asig_sample)0.24298017990326387, (asig_sample)0.25486565960451457,
    (asig_sample)0.26671275747489837, (asig_sample)0.27851968938505306, (asig_sample)0.29028467725446233,
    (asig_sample)0.30200594931922808, (asig_sample)0.31368174039889152, (asig_sample)0.32531029216226293,
    (asig_sample)0.33688985339222005, (asig_sample)0.34841868024943456, (asig_sample)0.35989503653498811,
    (asig_sample)0.37131719395183754, (asig_sample)0.38268343236508978, (asig_sample)0.3939920400610481,
    (asig_sample)0.40524131400498986, (asig_sample)0.41642956009763715, (asig_sample)0.42755509343028208,
    (asig_sample)0.43861623853852766, (asig_sample)0.44961132965460654, (asig_sample)0.46053871095824001,
    (asig_sample)0.47139673682599764, (asig_sample)0.48218377207912272, (asig_sample)0.49289819222978404,
    (asig_sample)0.50353838372571758, (asig_sample)0.51410274419322166, (asig_sample)0.52458968267846895,
    (asig_sample)0.53499761988709715, (asig_sample)0.54532498842204646, (asig_sample)0.55557023301960218,
    (asig_sample)0.56573181078361312, (asig_sample)0.57580819141784534, (asig_sample)0.58579785745643886,
    (asig_sample)0.59569930449243336, (asig_sample)0.60551104140432555, (asig_sample)0.61523159058062682,
    (asig_sample)0.62485948814238634, (asig_sample)0.63439328416364549, (asig_sample)0.64383154288979139,
    (asig_sample)0.65317284295377676, (asig_sample)0.66241577759017178, (asig_sample)0.67155895484701833,
    (asig_sample)0.68060099779545302, (asig_sample)0.68954054473706683, (asig_sample)0.69837624940897292,
    (asig_sample)0.70710678118654746, (asig_sample)0.71573082528381859, (asig_sample)0.72424708295146689,
    (asig_sample)0.7326542716724127, (asig_sample)0.74095112535495899, (asig_sample)0.74913639452345926,
    (asig_sample)0.75720884650648446, (asig_sample)0.76516726562245885, (asig_sample)0.77301045336273688,
    (asig_sample)0.78073722857209438, (asig_sample)0.78834642762660623, (asig_sample)0.79583690460888346,
    (asig_sample)0.80320753148064483, (asig_sample)0.81045719825259477, (asig_sample)0.81758481315158371,
    (asig_sample)0.82458930278502529, (asig_sample)0.83146961230254512, (asig_sample)0.83822470555483797,
    (asig_sample)0.84485356524970701, (asig_sample)0.8513551931052652, (asig_sample)0.85772861000027212,
    (asig_sample)0.8639728561215867, (asig_sample)0.87008699110871135, (asig_sample)0.87607009419540649,
    (asig_sample)0.88192126434835494, (asig_sample)0.88763962040285393, (asig_sample)0.89322430119551532,
    (asig_sample)0.89867446569395382, (asig_sample)0.90398929312344334, (asig_sample)0.90916798309052238,
    (asig_sample)0.91420975570353069, (asig_sample)0.91911385169005777, (asig_sample)0.92387953251128674,
    (asig_sample)0.92850608047321548, (asig_sample)0.93299279883473885, (asig_sample)0.93733901191257496,
    (asig_sample)0.94154406518302081, (asig_sample)0.94560732538052128, (asig_sample)0.94952818059303667,
    (asig_sample)0.95330604035419375, (asig_sample)0.95694033573220894, (asig_sample)0.96043051941556579,
    (asig_sample)0.96377606579543984, (asig_sample)0.96697647104485207, (asig_sample)0.97003125319454397,
    (asig_sample)0.97293995220556007, (asig_sample)0.97570213003852857, (asig_sample)0.97831737071962765,
    (asig_sample)0.98078528040323043, (asig_sample)0.98310548743121629, (asig_sample)0.98527764238894122,
    (asig_sample)0.98730141815785843, (asig_sample)0.98917650996478101, (asig_sample)0.99090263542778001,
    (asig_sample)0.99247953459870997, (asig_sample)0.99390697000235606, (asig_sample)0.99518472667219682,
    (asig_sample)0.996312612182778, (asig_sample)0.99729045667869021, (asig_sample)0.99811811290014918,
    (asig_sample)0.99879545620517241, (asig_sample)0.99932238458834954, (asig_sample)0.99969881869620425,
    (asig_sample)0.9999247018391445, 1.0, (asig_sample)0.9999247018391445, (asig_sample)0.99969881869620425,
    (asig_sample)0.99932238458834954, (asig_sample)0.99879545620517241, (asig_sample)0.99811811290014918,
    (asig_sample)0.99729045667869021, (asig_sample)0.996312612182778, (asig_sample)0.99518472667219693,
    (asig_sample)0.99390697000235606, (asig_sample)0.99247953459870997, (asig_sample)0.99090263542778001,
    (asig_sample)0.98917650996478101, (asig_sample)0.98730141815785843, (asig_sample)0.98527764238894122,
    (asig_sample)0.98310548743121629, (asig_sample)0.98078528040323043, (asig_sample)0.97831737071962765,
    (asig_sample)0.97570213003852857, (asig_sample)0.97293995220556018, (asig_sample)0.97003125319454397,
    (asig_sample)0.96697647104485207, (asig_sample)0.96377606579543984, (asig_sample)0.9604305194155659,
    (asig_sample)0.95694033573220894, (asig_sample)0.95330604035419386, (asig_sample)0.94952818059303667,
    (asig_sample)0.94560732538052139, (asig_sample)0.94154406518302081, (asig_sample)0.93733901191257496,
    (asig_sample)0.93299279883473885, (asig_sample)0.92850608047321559, (asig_sample)0.92387953251128674,
    (asig_sample)0.91911385169005777, (asig_sample)0.91420975570353069, (asig_sample)0.90916798309052249,
    (asig_sample)0.90398929312344345, (asig_sample)0.89867446569395393, (asig_sample)0.89322430119551521,
    (asig_sample)0.88763962040285393, (asig_sample)0.88192126434835505, (asig_sample)0.8760700941954066,
    (asig_sample)0.87008699110871146, (asig_sample)0.86397285612158681, (asig_sample)0.85772861000027212,
    (asig_sample)0.8513551931052652, (asig_sample)0.84485356524970723, (asig_sample)0.83822470555483819,
    (asig_sample)0.83146961230254546, (asig_sample)0.82458930278502529, (asig_sample)0.81758481315158371,
    (asig_sample)0.81045719825259477, (asig_sample)0.80320753148064494, (asig_sample)0.79583690460888357,
    (asig_sample)0.78834642762660634, (asig_sample)0.7807372285720946, (asig_sample)0.7730104533627371,
    (asig_sample)0.76516726562245907, (asig_sample)0.75720884650648479, (asig_sample)0.74913639452345926,
    (asig_sample)0.74095112535495899, (asig_sample)0.73265427167241282, (asig_sample)0.724247082951467,
    (asig_sample)0.71573082528381871, (asig_sample)0.70710678118654757, (asig_sample)0.69837624940897292,
    (asig_sample)0.68954054473706705, (asig_sample)0.68060099779545324, (asig_sample)0.67155895484701855,
    (asig_sample)0.66241577759017201, (asig_sample)0.65317284295377664, (asig_sample)0.64383154288979139,
    (asig_sample)0.63439328416364549, (asig_sample)0.62485948814238634, (asig_sample)0.61523159058062693,
    (asig_sample)0.60551104140432555, (asig_sample)0.59569930449243347, (asig_sample)0.58579785745643898,
    (asig_sample)0.57580819141784545, (asig_sample)0.56573181078361345, (asig_sample)0.55557023301960218,
    (asig_sample)0.54532498842204635, (asig_sample)0.53499761988709715, (asig_sample)0.52458968267846895,
    (asig_sample)0.51410274419322177, (asig_sample)0.50353838372571758, (asig_sample)0.49289819222978415,
    (asig_sample)0.48218377207912289, (asig_sample)0.47139673682599781, (asig_sample)0.46053871095824023,
    (asig_sample)0.44961132965460687, (asig_sample)0.43861623853852755, (asig_sample)0.42755509343028203,
    (asig_sample)0.41642956009763715, (asig_sample)0.40524131400498986, (asig_sample)0.39399204006104815,
    (asig_sample)0.38268343236508984, (asig_sample)0.37131719395183765, (asig_sample)0.35989503653498833,
    (asig_sample)0.34841868024943479, (asig_sample)0.33688985339222027, (asig_sample)0.3253102921622632,
    (asig_sample)0.31368174039889141, (asig_sample)0.30200594931922803, (asig_sample)0.29028467725446233,
    (asig_sample)0.27851968938505312, (asig_sample)0.26671275747489848, (asig_sample)0.25486565960451468,
    (asig_sample)0.24298017990326404, (asig_sample)0.2310581082806713, (asig_sample)0.21910124015687002,
    (asig_sample)0.20711137619221884, (asig_sample)0.19509032201612858, (asig_sample)0.1830398879551409,
    (asig_sample)0.17096188876030119, (asig_sample)0.15885814333386145, (asig_sample)0.1467304744553618,
    (asig_sample)0.13458070850712628, (asig_sample)0.12241067519921635, (asig_sample)0.11022220729388325,
    (asig_sample)0.09801714032956084, (asig_sample)0.085797312344440158, (asig_sample)0.073564563599667745,
    (asig_sample)0.061320736302208495, (asig_sample)0.049067674327417973, (asig_sample)0.036807222941358832,
    (asig_sample)0.024541228522912326, (asig_sample)0.012271538285720007, (asig_sample)1.2246467991473532e-16,
    (asig_sample)-0.012271538285719761, (asig_sample)-0.024541228522912083, (asig_sample)-0.036807222941358582,
    (asig_sample)-0.049067674327417724, (asig_sample)-0.061320736302208245, (asig_sample)-0.073564563599667496,
    (asig_sample)-0.085797312344439922, (asig_sample)-0.09801714032956059, (asig_sample)-0.110222207293883,
    (asig_sample)-0.1224106751992161, (asig_sample)-0.13458070850712606, (asig_sample)-0.14673047445536158,
    (asig_sample)-0.15885814333386122, (asig_sample)-0.17096188876030097, (asig_sample)-0.18303988795514067,
    (asig_sample)-0.19509032201612836, (asig_sample)-0.20711137619221862, (asig_sample)-0.21910124015686983,
    (asig_sample)-0.23105810828067111, (asig_sample)-0.24298017990326382, (asig_sample)-0.25486565960451446,
    (asig_sample)-0.26671275747489825, (asig_sample)-0.27851968938505289, (asig_sample)-0.29028467725446216,
    (asig_sample)-0.30200594931922781, (asig_sample)-0.31368174039889118, (asig_sample)-0.32531029216226304,
    (asig_sample)-0.33688985339222011, (asig_sample)-0.34841868024943456, (asig_sample)-0.35989503653498811,
    (asig_sample)-0.37131719395183749, (asig_sample)-0.38268343236508967, (asig_sample)-0.39399204006104793,
    (asig_sample)-0.40524131400498969, (asig_sample)-0.41642956009763693, (asig_sample)-0.42755509343028181,
    (asig_sample)-0.43861623853852733, (asig_sample)-0.44961132965460665, (asig_sample)-0.46053871095824006,
    (asig_sample)-0.47139673682599764, (asig_sample)-0.48218377207912272, (asig_sample)-0.49289819222978393,
    (asig_sample)-0.50353838372571746, (asig_sample)-0.51410274419322155, (asig_sample)-0.52458968267846873,
    (asig_sample)-0.53499761988709693, (asig_sample)-0.54532498842204613, (asig_sample)-0.55557023301960196,
    (asig_sample)-0.56573181078361323, (asig_sample)-0.57580819141784534, (asig_sample)-0.58579785745643886,
    (asig_sample)-0.59569930449243325, (asig_sample)-0.60551104140432543, (asig_sample)-0.61523159058062671,
    (asig_sample)-0.62485948814238623, (asig_sample)-0.63439328416364527, (asig_sample)-0.64383154288979128,
    (asig_sample)-0.65317284295377653, (asig_sample)-0.66241577759017178, (asig_sample)-0.67155895484701844,
    (asig_sample)-0.68060099779545302, (asig_sample)-0.68954054473706683, (asig_sample)-0.6983762494089728,
    (asig_sample)-0.70710678118654746, (asig_sample)-0.71573082528381848, (asig_sample)-0.72424708295146667,
    (asig_sample)-0.73265427167241259, (asig_sample)-0.74095112535495877, (asig_sample)-0.74913639452345904,
    (asig_sample)-0.75720884650648423, (asig_sample)-0.76516726562245885, (asig_sample)-0.77301045336273666,
    (asig_sample)-0.78073722857209438, (asig_sample)-0.78834642762660589, (asig_sample)-0.79583690460888334,
    (asig_sample)-0.80320753148064505, (asig_sample)-0.81045719825259466, (asig_sample)-0.81758481315158371,
    (asig_sample)-0.82458930278502507, (asig_sample)-0.83146961230254524, (asig_sample)-0.83822470555483775,
    (asig_sample)-0.84485356524970712, (asig_sample)-0.85135519310526486, (asig_sample)-0.85772861000027201,
    (asig_sample)-0.86397285612158647, (asig_sample)-0.87008699110871135, (asig_sample)-0.87607009419540671,
    (asig_sample)-0.88192126434835494, (asig_sample)-0.88763962040285405, (asig_sample)-0.89322430119551521,
    (asig_sample)-0.89867446569395382, (asig_sample)-0.90398929312344312, (asig_sample)-0.90916798309052238,
    (asig_sample)-0.91420975570353047, (asig_sample)-0.91911385169005766, (asig_sample)-0.92387953251128652,
    (asig_sample)-0.92850608047321548, (asig_sample)-0.93299279883473896, (asig_sample)-0.93733901191257485,
    (asig_sample)-0.94154406518302081, (asig_sample)-0.94560732538052117, (asig_sample)-0.94952818059303667,
    (asig_sample)-0.95330604035419375, (asig_sample)-0.95694033573220882, (asig_sample)-0.96043051941556568,
    (asig_sample)-0.96377606579543984, (asig_sample)-0.96697647104485218, (asig_sample)-0.97003125319454397,
    (asig_sample)-0.97293995220556018, (asig_sample)-0.97570213003852846, (asig_sample)-0.97831737071962765,
    (asig_sample)-0.98078528040323032, (asig_sample)-0.98310548743121629, (asig_sample)-0.98527764238894111,
    (asig_sample)-0.98730141815785832, (asig_sample)-0.9891765099647809, (asig_sample)-0.99090263542778001,
    (asig_sample)-0.99247953459871008, (asig_sample)-0.99390697000235606, (asig_sample)-0.99518472667219693,
    (asig_sample)-0.996312612182778, (asig_sample)-0.99729045667869021, (asig_sample)-0.99811811290014918,
    (asig_sample)-0.99879545620517241, (asig_sample)-0.99932238458834943, (asig_sample)-0.99969881869620425,
    (asig_sample)-0.9999247018391445, -1.0, (asig_sample)-0.9999247018391445, (asig_sample)-0.99969881869620425,
    (asig_sample)-0.99932238458834954, (asig_sample)-0.99879545620517241, (asig_sample)-0.99811811290014918,
    (asig_sample)-0.99729045667869021, (asig_sample)-0.996312612182778, (asig_sample)-0.99518472667219693,
    (asig_sample)-0.99390697000235606, (asig_sample)-0.99247953459871008, (asig_sample)-0.99090263542778001,
    (asig_sample)-0.9891765099647809, (asig_sample)-0.98730141815785843, (asig_sample)-0.98527764238894122,
    (asig_sample)-0.9831054874312164, (asig_sample)-0.98078528040323043, (asig_sample)-0.97831737071962777,
    (asig_sample)-0.97570213003852857, (asig_sample)-0.97293995220556029, (asig_sample)-0.97003125319454397,
    (asig_sample)-0.96697647104485229, (asig_sample)-0.96377606579543995, (asig_sample)-0.96043051941556579,
    (asig_sample)-0.95694033573220894, (asig_sample)-0.95330604035419375, (asig_sample)-0.94952818059303679,
    (asig_sample)-0.94560732538052128, (asig_sample)-0.94154406518302092, (asig_sample)-0.93733901191257496,
    (asig_sample)-0.93299279883473907, (asig_sample)-0.92850608047321559, (asig_sample)-0.92387953251128663,
    (asig_sample)-0.91911385169005788, (asig_sample)-0.91420975570353058, (asig_sample)-0.90916798309052249,
    (asig_sample)-0.90398929312344334, (asig_sample)-0.89867446569395404, (asig_sample)-0.89322430119551532,
    (asig_sample)-0.88763962040285416, (asig_sample)-0.88192126434835505, (asig_sample)-0.87607009419540693,
    (asig_sample)-0.87008699110871146, (asig_sample)-0.8639728561215867, (asig_sample)-0.85772861000027223,
    (asig_sample)-0.85135519310526508, (asig_sample)-0.84485356524970734, (asig_sample)-0.83822470555483797,
    (asig_sample)-0.83146961230254557, (asig_sample)-0.82458930278502529, (asig_sample)-0.81758481315158404,
    (asig_sample)-0.81045719825259488, (asig_sample)-0.80320753148064528, (asig_sample)-0.79583690460888368,
    (asig_sample)-0.78834642762660612, (asig_sample)-0.78073722857209471, (asig_sample)-0.77301045336273688,
    (asig_sample)-0.76516726562245918, (asig_sample)-0.75720884650648457, (asig_sample)-0.7491363945234597,
    (asig_sample)-0.74095112535495922, (asig_sample)-0.73265427167241315, (asig_sample)-0.72424708295146711,
    (asig_sample)-0.71573082528381904, (asig_sample)-0.70710678118654768, (asig_sample)-0.69837624940897269,
    (asig_sample)-0.68954054473706716, (asig_sample)-0.68060099779545302, (asig_sample)-0.67155895484701866,
    (asig_sample)-0.66241577759017178, (asig_sample)-0.65317284295377709, (asig_sample)-0.6438315428897915,
    (asig_sample)-0.63439328416364593, (asig_sample)-0.62485948814238645, (asig_sample)-0.61523159058062737,
    (asig_sample)-0.60551104140432566, (asig_sample)-0.59569930449243325, (asig_sample)-0.58579785745643909,
    (asig_sample)-0.57580819141784523, (asig_sample)-0.56573181078361356, (asig_sample)-0.55557023301960218,
    (asig_sample)-0.5453249884220468, (asig_sample)-0.53499761988709726, (asig_sample)-0.52458968267846939,
    (asig_sample)-0.51410274419322188, (asig_sample)-0.50353838372571813, (asig_sample)-0.49289819222978426,
    (asig_sample)-0.48218377207912261, (asig_sample)-0.47139673682599792, (asig_sample)-0.46053871095823995,
    (asig_sample)-0.44961132965460698, (asig_sample)-0.43861623853852766, (asig_sample)-0.42755509343028253,
    (asig_sample)-0.41642956009763726, (asig_sample)-0.40524131400499042, (asig_sample)-0.39399204006104827,
    (asig_sample)-0.38268343236509039, (asig_sample)-0.37131719395183777, (asig_sample)-0.359895036534988,
    (asig_sample)-0.3484186802494349, (asig_sample)-0.33688985339222, (asig_sample)-0.32531029216226331,
    (asig_sample)-0.31368174039889152, (asig_sample)-0.30200594931922853, (asig_sample)-0.29028467725446244,
    (asig_sample)-0.27851968938505367, (asig_sample)-0.26671275747489859, (asig_sample)-0.25486565960451435,
    (asig_sample)-0.24298017990326418, (asig_sample)-0.23105810828067103, (asig_sample)-0.21910124015687016,
    (asig_sample)-0.20711137619221853, (asig_sample)-0.19509032201612872, (asig_sample)-0.18303988795514103,
    (asig_sample)-0.17096188876030177, (asig_sample)-0.15885814333386158, (asig_sample)-0.14673047445536239,
    (asig_sample)-0.13458070850712642, (asig_sample)-0.12241067519921603, (asig_sample)-0.11022220729388338,
    (asig_sample)-0.09801714032956052, (asig_sample)-0.085797312344440282, (asig_sample)-0.073564563599667426,
    (asig_sample)-0.06132073630220905, (asig_sample)-0.049067674327418091, (asig_sample)-0.036807222941359394,
    (asig_sample)-0.024541228522912451, (asig_sample)-0.012271538285720572, 0.0
};

/* Convert a table position into a fraction of a complete cycle. */
static const asig_sample ONE_OVER_512 = 1.0 / 512.0;

static asig_sample phase_remainder(asig_sample pos)
{
#ifdef ASIG_USE_DOUBLE
    return fmod(pos, 512);
#else
    return fmodf(pos, 512);
#endif // ASIG_USE_DOUBLE
}

static asig_sample Sine_clip(asig_sample x)
{
    if (x < 0)
    {
        x += ((int)(-x * ONE_OVER_512) + 1) * 512;
        if (x >= 512)
            x = 0;
    }
    else if (x >= 512)
    {
        x -= (int)(x * ONE_OVER_512) * 512;
    }

    return x;
}

static void readframes_ii(asig_sine *self)
{
    asig_sample *output = self->base.data;
    int frames = self->base.bufsize;
    asig_sample inc, fr, ph, pos;
    int i;
    int ipart;

    fr = (asig_sample)self->freq;
    ph = (asig_sample)(self->phase * 512);
    inc = (asig_sample)(fr * 512 / self->base.sr);

    for (i = 0; i < frames; i++)
    {
        self->pointer_pos = Sine_clip(self->pointer_pos);
        pos = self->pointer_pos + ph;

        if (pos >= 512)
            pos -= 512;

        if (pos < 0 || pos >= 512)
        {
            pos = phase_remainder(pos);
            if (pos < 0)
                pos += 512;

            /* Negative remainders can round up to the endpoint. */
            if (pos >= 512)
                pos -= 512;
        }

        ipart = (int)pos;
        output[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (pos - ipart);
        self->pointer_pos += inc;
    }
}

static void readframes_ai(asig_sine *self)
{
    asig_sample *output = self->base.data;
    int frames = self->base.bufsize;
    asig_sample inc, ph, pos, fac;
    int i;
    int ipart;

    const asig_sample *fr = self->freq_stream->data;
    ph = (asig_sample)(self->phase * 512);

    fac = (asig_sample)(512 / self->base.sr);

    for (i = 0; i < frames; i++)
    {
        inc = fr[i] * fac;
        self->pointer_pos = Sine_clip(self->pointer_pos);
        pos = self->pointer_pos + ph;

        if (pos >= 512)
            pos -= 512;

        if (pos < 0 || pos >= 512)
        {
            pos = phase_remainder(pos);
            if (pos < 0)
                pos += 512;

            /* Negative remainders can round up to the endpoint. */
            if (pos >= 512)
                pos -= 512;
        }

        ipart = (int)pos;
        output[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (pos - ipart);
        self->pointer_pos += inc;
    }
}

static void readframes_ia(asig_sine *self)
{
    asig_sample *output = self->base.data;
    int frames = self->base.bufsize;
    asig_sample inc, fr, pos;
    int i;
    int ipart;

    fr = (asig_sample)self->freq;
    const asig_sample *ph = self->phase_stream->data;
    inc = (asig_sample)(fr * 512 / self->base.sr);

    for (i = 0; i < frames; i++)
    {
        self->pointer_pos = Sine_clip(self->pointer_pos);
        pos = self->pointer_pos + ph[i] * 512;

        if (pos >= 512)
            pos -= 512;

        if (pos < 0 || pos >= 512)
        {
            pos = phase_remainder(pos);
            if (pos < 0)
                pos += 512;

            /* Negative remainders can round up to the endpoint. */
            if (pos >= 512)
                pos -= 512;
        }

        ipart = (int)pos;
        output[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (pos - ipart);
        self->pointer_pos += inc;
    }
}

static void readframes_aa(asig_sine *self)
{
    asig_sample *output = self->base.data;
    int frames = self->base.bufsize;
    asig_sample inc, pos, fac;
    int i;
    int ipart;

    const asig_sample *fr = self->freq_stream->data;
    const asig_sample *ph = self->phase_stream->data;

    fac = (asig_sample)(512 / self->base.sr);

    for (i = 0; i < frames; i++)
    {
        inc = fr[i] * fac;
        self->pointer_pos = Sine_clip(self->pointer_pos);
        pos = self->pointer_pos + ph[i] * 512;

        if (pos >= 512)
            pos -= 512;

        if (pos < 0 || pos >= 512)
        {
            pos = phase_remainder(pos);
            if (pos < 0)
                pos += 512;

            /* Negative remainders can round up to the endpoint. */
            if (pos >= 512)
                pos -= 512;
        }

        ipart = (int)pos;
        output[i] = SINE_ARRAY[ipart] + (SINE_ARRAY[ipart + 1] - SINE_ARRAY[ipart]) * (pos - ipart);
        self->pointer_pos += inc;
    }
}

static void select_kernel(asig_sine *self)
{
    static void (*const kernels[2][2])(asig_sine *) = {
        {readframes_ii, readframes_ia}, {readframes_ai, readframes_aa}
    };
    self->kernel = kernels[self->freq_stream != NULL][self->phase_stream != NULL];
}

static void stream_process(void *object)
{
    asig_sine_process(object);
}

asig_status asig_sine_init(asig_sine *self, double sample_rate, int frames, const asig_allocator *allocator)
{
    asig_status status;
    asig_allocator selected;

    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    /* Preserve an allocator descriptor stored inside self before clearing it. */
    selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));

    if (!asig_allocator_is_valid(&selected))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    status = asig_object_init(&self->base, sample_rate, frames, &selected, stream_process, self);

    if (status != ASIG_OK)
        return status;

    self->freq = 1000;

    select_kernel(self);

    return ASIG_OK;
}

void asig_sine_destroy(asig_sine *self)
{
    if (!self)
        return;

    asig_object_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

void asig_sine_reset(asig_sine *self)
{
    if (self)
        self->pointer_pos = 0;
}

void asig_sine_set_freq(asig_sine *self, double value)
{
    self->freq = value;
    self->freq_stream = NULL;
    select_kernel(self);
}

void asig_sine_set_freq_stream(asig_sine *self, const asig_stream *source)
{
    self->freq_stream = source;
    select_kernel(self);
}

void asig_sine_set_phase(asig_sine *self, double value)
{
    self->phase = value;
    self->phase_stream = NULL;
    select_kernel(self);
}

void asig_sine_set_phase_stream(asig_sine *self, const asig_stream *source)
{
    self->phase_stream = source;
    select_kernel(self);
}

void asig_sine_process(asig_sine *self)
{
    self->kernel(self);
    self->base.postprocess(&self->base);
}

void asig_sine_set_mul(asig_sine *self, double value)
{
    asig_object_set_mul(&self->base, value);
}

void asig_sine_set_mul_stream(asig_sine *self, const asig_stream *source)
{
    asig_object_set_mul_stream(&self->base, source);
}

void asig_sine_set_add(asig_sine *self, double value)
{
    asig_object_set_add(&self->base, value);
}

void asig_sine_set_add_stream(asig_sine *self, const asig_stream *source)
{
    asig_object_set_add_stream(&self->base, source);
}

void asig_sine_set_sub(asig_sine *self, double value)
{
    asig_object_set_sub(&self->base, value);
}

void asig_sine_set_sub_stream(asig_sine *self, const asig_stream *source)
{
    asig_object_set_sub_stream(&self->base, source);
}

void asig_sine_set_div(asig_sine *self, double value)
{
    asig_object_set_div(&self->base, value);
}

void asig_sine_set_div_stream(asig_sine *self, const asig_stream *source)
{
    asig_object_set_div_stream(&self->base, source);
}

void asig_sine_play(asig_sine *self)
{
    asig_object_play(&self->base);
}

void asig_sine_out(asig_sine *self, int channel)
{
    asig_object_out(&self->base, channel);
}

void asig_sine_stop(asig_sine *self)
{
    asig_object_stop(&self->base);
}

asig_stream *asig_sine_get_stream(asig_sine *self)
{
    return &self->base.stream;
}

asig_sample *asig_sine_get_data(asig_sine *self)
{
    return self->base.data;
}

asig_status asig_sine_init_from_server(asig_sine *self, const asig_server *server, const asig_allocator *allocator)
{
    return asig_sine_init(self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0, allocator);
}
