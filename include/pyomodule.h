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

#ifndef _PYOMODULE_H
#define _PYOMODULE_H

#include "Python.h"

#include <stdint.h>
#include <math.h>

#define PYO_VERSION "1.1.0"

#define MAX_NBR_SERVER 256
#define PYO_NUM_RND_OBJS 29

#define PYO_MIDI_DEVICE_CAPACITY 64
#define PYO_MIDI_EVENT_CAPACITY 200

typedef struct Server Server;

static inline long
Pyo_CallMethod_AsLong(PyObject *obj, const char *method)
{
    PyObject *tmp = PyObject_CallMethod(obj, method, NULL);
    long value = -1;

    if (tmp == NULL)
    {
        PyErr_Print();
        return value;
    }

    value = PyLong_AsLong(tmp);
    Py_DECREF(tmp);
    return value;
}

static inline double
Pyo_CallMethod_AsDouble(PyObject *obj, const char *method)
{
    PyObject *tmp = PyObject_CallMethod(obj, method, NULL);
    double value = 0.0;

    if (tmp == NULL)
    {
        PyErr_Print();
        return value;
    }

    value = PyFloat_AsDouble(tmp);
    Py_DECREF(tmp);
    return value;
}

typedef enum
{
    PYO_RUNTIME_TYPE_SERVER = 0,
    PYO_RUNTIME_TYPE_STREAM,
    PYO_RUNTIME_TYPE_TRIGGER_STREAM,
    PYO_RUNTIME_TYPE_PV_STREAM,
    PYO_RUNTIME_TYPE_DUMMY,
    PYO_RUNTIME_TYPE_TRIGGER_DUMMY,
    PYO_RUNTIME_TYPE_TABLE_STREAM,
    PYO_RUNTIME_TYPE_MATRIX_STREAM,
    PYO_RUNTIME_TYPE_SIG,
    PYO_RUNTIME_TYPE_SIGTO,
    PYO_RUNTIME_TYPE_VARPORT,
    PYO_RUNTIME_TYPE_MIX,
    PYO_RUNTIME_TYPE_INPUTFADER,
    PYO_RUNTIME_TYPE_MIDI_LISTENER,
    PYO_RUNTIME_TYPE_MIDI_DISPATCHER,
    PYO_RUNTIME_TYPE_OSC_LISTENER,
    PYO_RUNTIME_TYPE_OSC_RECEIVE,
    PYO_RUNTIME_TYPE_OSC_RECEIVER,
    PYO_RUNTIME_TYPE_OSC_SEND,
    PYO_RUNTIME_TYPE_OSC_DATA_SEND,
    PYO_RUNTIME_TYPE_OSC_DATA_RECEIVE,
    PYO_RUNTIME_TYPE_OSC_LIST_RECEIVE,
    PYO_RUNTIME_TYPE_OSC_LIST_RECEIVER,
    PYO_RUNTIME_TYPE_PATTERN,
    PYO_RUNTIME_TYPE_SCORE,
    PYO_RUNTIME_TYPE_CALLAFTER,
    PYO_RUNTIME_TYPE_CALLALWAYS,
    PYO_RUNTIME_TYPE_M_SIN,
    PYO_RUNTIME_TYPE_M_COS,
    PYO_RUNTIME_TYPE_M_TAN,
    PYO_RUNTIME_TYPE_M_ABS,
    PYO_RUNTIME_TYPE_M_SQRT,
    PYO_RUNTIME_TYPE_M_LOG,
    PYO_RUNTIME_TYPE_M_LOG2,
    PYO_RUNTIME_TYPE_M_LOG10,
    PYO_RUNTIME_TYPE_M_POW,
    PYO_RUNTIME_TYPE_M_ATAN2,
    PYO_RUNTIME_TYPE_M_FLOOR,
    PYO_RUNTIME_TYPE_M_CEIL,
    PYO_RUNTIME_TYPE_M_ROUND,
    PYO_RUNTIME_TYPE_M_TANH,
    PYO_RUNTIME_TYPE_M_EXP,
    PYO_RUNTIME_TYPE_M_DIV,
    PYO_RUNTIME_TYPE_M_SUB,
    PYO_RUNTIME_TYPE_FOLLOWER,
    PYO_RUNTIME_TYPE_FOLLOWER2,
    PYO_RUNTIME_TYPE_ZCROSS,
    PYO_RUNTIME_TYPE_YIN,
    PYO_RUNTIME_TYPE_CENTROID,
    PYO_RUNTIME_TYPE_ATTACK_DETECTOR,
    PYO_RUNTIME_TYPE_SCOPE,
    PYO_RUNTIME_TYPE_PEAKAMP,
    PYO_RUNTIME_TYPE_RMS,
    PYO_RUNTIME_TYPE_CHORUS,
    PYO_RUNTIME_TYPE_BANDSPLITTER,
    PYO_RUNTIME_TYPE_BANDSPLIT,
    PYO_RUNTIME_TYPE_FOURBAND_MAIN,
    PYO_RUNTIME_TYPE_FOURBAND,
    PYO_RUNTIME_TYPE_MULTIBAND_MAIN,
    PYO_RUNTIME_TYPE_MULTIBAND,
    PYO_RUNTIME_TYPE_COMPRESS,
    PYO_RUNTIME_TYPE_GATE,
    PYO_RUNTIME_TYPE_BALANCE,
    PYO_RUNTIME_TYPE_EXPAND,
    PYO_RUNTIME_TYPE_CONVOLVE,
    PYO_RUNTIME_TYPE_IRWINSINC,
    PYO_RUNTIME_TYPE_IRPULSE,
    PYO_RUNTIME_TYPE_IRAVERAGE,
    PYO_RUNTIME_TYPE_IRFM,
    PYO_RUNTIME_TYPE_DISTO,
    PYO_RUNTIME_TYPE_CLIP,
    PYO_RUNTIME_TYPE_MIRROR,
    PYO_RUNTIME_TYPE_WRAP,
    PYO_RUNTIME_TYPE_DEGRADE,
    PYO_RUNTIME_TYPE_DELAY,
    PYO_RUNTIME_TYPE_SDELAY,
    PYO_RUNTIME_TYPE_WAVEGUIDE,
    PYO_RUNTIME_TYPE_ALLPASSWG,
    PYO_RUNTIME_TYPE_MIN,
    PYO_RUNTIME_TYPE_MAX,
    PYO_RUNTIME_TYPE_DELAY1,
    PYO_RUNTIME_TYPE_SMOOTHDELAY,
    PYO_RUNTIME_TYPE_EXPRER,
    PYO_RUNTIME_TYPE_EXPR,
    PYO_RUNTIME_TYPE_FADER,
    PYO_RUNTIME_TYPE_ADSR,
    PYO_RUNTIME_TYPE_LINSEG,
    PYO_RUNTIME_TYPE_EXPSEG,
    PYO_RUNTIME_TYPE_FFTMAIN,
    PYO_RUNTIME_TYPE_FFT,
    PYO_RUNTIME_TYPE_IFFT,
    PYO_RUNTIME_TYPE_CARTOPOLMAIN,
    PYO_RUNTIME_TYPE_POLTOCARMAIN,
    PYO_RUNTIME_TYPE_CARTOPOL,
    PYO_RUNTIME_TYPE_POLTOCAR,
    PYO_RUNTIME_TYPE_FRAMEDELTAMAIN,
    PYO_RUNTIME_TYPE_FRAMEDELTA,
    PYO_RUNTIME_TYPE_FRAMEACCUMMAIN,
    PYO_RUNTIME_TYPE_FRAMEACCUM,
    PYO_RUNTIME_TYPE_VECTRALMAIN,
    PYO_RUNTIME_TYPE_VECTRAL,
    PYO_RUNTIME_TYPE_CVLVERB,
    PYO_RUNTIME_TYPE_SPECTRUM,
    PYO_RUNTIME_TYPE_IFFTMATRIX,
    PYO_RUNTIME_TYPE_BIQUAD,
    PYO_RUNTIME_TYPE_BIQUADX,
    PYO_RUNTIME_TYPE_BIQUADA,
    PYO_RUNTIME_TYPE_EQ,
    PYO_RUNTIME_TYPE_PORT,
    PYO_RUNTIME_TYPE_TONE,
    PYO_RUNTIME_TYPE_ATONE,
    PYO_RUNTIME_TYPE_DCBLOCK,
    PYO_RUNTIME_TYPE_ALLPASS,
    PYO_RUNTIME_TYPE_ALLPASS2,
    PYO_RUNTIME_TYPE_PHASER,
    PYO_RUNTIME_TYPE_VOCODER,
    PYO_RUNTIME_TYPE_SVF,
    PYO_RUNTIME_TYPE_SVF2,
    PYO_RUNTIME_TYPE_AVERAGE,
    PYO_RUNTIME_TYPE_RESON,
    PYO_RUNTIME_TYPE_RESONX,
    PYO_RUNTIME_TYPE_BUTLP,
    PYO_RUNTIME_TYPE_BUTHP,
    PYO_RUNTIME_TYPE_BUTBP,
    PYO_RUNTIME_TYPE_BUTBR,
    PYO_RUNTIME_TYPE_COMPLEXRES,
    PYO_RUNTIME_TYPE_MOOGLP,
    PYO_RUNTIME_TYPE_FREEVERB,
    PYO_RUNTIME_TYPE_GRANULATOR,
    PYO_RUNTIME_TYPE_LOOPER,
    PYO_RUNTIME_TYPE_LOOPERTIMESTREAM,
    PYO_RUNTIME_TYPE_GRANULE,
    PYO_RUNTIME_TYPE_MAINPARTICLE,
    PYO_RUNTIME_TYPE_PARTICLE,
    PYO_RUNTIME_TYPE_MAINPARTICLE2,
    PYO_RUNTIME_TYPE_PARTICLE2,
    PYO_RUNTIME_TYPE_HARMONIZER,
    PYO_RUNTIME_TYPE_HILBERTMAIN,
    PYO_RUNTIME_TYPE_HILBERT,
    PYO_RUNTIME_TYPE_INPUT,
    PYO_RUNTIME_TYPE_LFO,
    PYO_RUNTIME_TYPE_HRTFDATA,
    PYO_RUNTIME_TYPE_HRTFSPATTER,
    PYO_RUNTIME_TYPE_HRTF,
    PYO_RUNTIME_TYPE_BINAURALER,
    PYO_RUNTIME_TYPE_BINAURAL,
    PYO_RUNTIME_TYPE_MATRIXPOINTER,
    PYO_RUNTIME_TYPE_TRIG,
    PYO_RUNTIME_TYPE_METRO,
    PYO_RUNTIME_TYPE_SEQER,
    PYO_RUNTIME_TYPE_SEQ,
    PYO_RUNTIME_TYPE_CLOUDER,
    PYO_RUNTIME_TYPE_CLOUD,
    PYO_RUNTIME_TYPE_BEATER,
    PYO_RUNTIME_TYPE_BEAT,
    PYO_RUNTIME_TYPE_BEATTAPSTREAM,
    PYO_RUNTIME_TYPE_BEATAMPSTREAM,
    PYO_RUNTIME_TYPE_BEATDURSTREAM,
    PYO_RUNTIME_TYPE_BEATENDSTREAM,
    PYO_RUNTIME_TYPE_TRIGBURSTER,
    PYO_RUNTIME_TYPE_TRIGBURST,
    PYO_RUNTIME_TYPE_TRIGBURSTTAPSTREAM,
    PYO_RUNTIME_TYPE_TRIGBURSTAMPSTREAM,
    PYO_RUNTIME_TYPE_TRIGBURSTDURSTREAM,
    PYO_RUNTIME_TYPE_TRIGBURSTENDSTREAM,
    PYO_RUNTIME_TYPE_MIDICTL,
    PYO_RUNTIME_TYPE_CTLSCAN,
    PYO_RUNTIME_TYPE_CTLSCAN2,
    PYO_RUNTIME_TYPE_MIDINOTE,
    PYO_RUNTIME_TYPE_NOTEIN,
    PYO_RUNTIME_TYPE_NOTEINTRIG,
    PYO_RUNTIME_TYPE_BENDIN,
    PYO_RUNTIME_TYPE_TOUCHIN,
    PYO_RUNTIME_TYPE_PROGRAMIN,
    PYO_RUNTIME_TYPE_MIDIADSR,
    PYO_RUNTIME_TYPE_MIDIDELADSR,
    PYO_RUNTIME_TYPE_RAWMIDI,
    PYO_RUNTIME_TYPE_MIDILINSEG,
    PYO_RUNTIME_TYPE_MMLMAIN,
    PYO_RUNTIME_TYPE_MML,
    PYO_RUNTIME_TYPE_MMLFREQSTREAM,
    PYO_RUNTIME_TYPE_MMLAMPSTREAM,
    PYO_RUNTIME_TYPE_MMLDURSTREAM,
    PYO_RUNTIME_TYPE_MMLENDSTREAM,
    PYO_RUNTIME_TYPE_MMLXSTREAM,
    PYO_RUNTIME_TYPE_MMLYSTREAM,
    PYO_RUNTIME_TYPE_MMLZSTREAM,
    PYO_RUNTIME_TYPE_NOISE,
    PYO_RUNTIME_TYPE_PINKNOISE,
    PYO_RUNTIME_TYPE_BROWNNOISE,
    PYO_RUNTIME_TYPE_OSCBANK,
    PYO_RUNTIME_TYPE_SINE,
    PYO_RUNTIME_TYPE_FASTSINE,
    PYO_RUNTIME_TYPE_SINELOOP,
    PYO_RUNTIME_TYPE_FM,
    PYO_RUNTIME_TYPE_CROSSFM,
    PYO_RUNTIME_TYPE_BLIT,
    PYO_RUNTIME_TYPE_ROSSLER,
    PYO_RUNTIME_TYPE_ROSSLERALT,
    PYO_RUNTIME_TYPE_LORENZ,
    PYO_RUNTIME_TYPE_LORENZALT,
    PYO_RUNTIME_TYPE_CHENLEE,
    PYO_RUNTIME_TYPE_CHENLEEALT,
    PYO_RUNTIME_TYPE_PHASOR,
    PYO_RUNTIME_TYPE_POINTER,
    PYO_RUNTIME_TYPE_POINTER2,
    PYO_RUNTIME_TYPE_TABLEINDEX,
    PYO_RUNTIME_TYPE_LOOKUP,
    PYO_RUNTIME_TYPE_PULSAR,
    PYO_RUNTIME_TYPE_TABLEREAD,
    PYO_RUNTIME_TYPE_OSC,
    PYO_RUNTIME_TYPE_OSCLOOP,
    PYO_RUNTIME_TYPE_OSCTRIG,
    PYO_RUNTIME_TYPE_SUMOSC,
    PYO_RUNTIME_TYPE_SUPERSAW,
    PYO_RUNTIME_TYPE_RCOSC,
    PYO_RUNTIME_TYPE_TABLESCALE,
    PYO_RUNTIME_TYPE_TABLEFILL,
    PYO_RUNTIME_TYPE_TABLESCAN,
    PYO_RUNTIME_TYPE_PANNER,
    PYO_RUNTIME_TYPE_PAN,
    PYO_RUNTIME_TYPE_SPANNER,
    PYO_RUNTIME_TYPE_SPAN,
    PYO_RUNTIME_TYPE_SWITCHER,
    PYO_RUNTIME_TYPE_SWITCH,
    PYO_RUNTIME_TYPE_VOICEMANAGER,
    PYO_RUNTIME_TYPE_MIXER,
    PYO_RUNTIME_TYPE_MIXERVOICE,
    PYO_RUNTIME_TYPE_SELECTOR,
    PYO_RUNTIME_TYPE_RANDI,
    PYO_RUNTIME_TYPE_RANDH,
    PYO_RUNTIME_TYPE_RANDDUR,
    PYO_RUNTIME_TYPE_CHOICE,
    PYO_RUNTIME_TYPE_RANDINT,
    PYO_RUNTIME_TYPE_XNOISE,
    PYO_RUNTIME_TYPE_XNOISEMIDI,
    PYO_RUNTIME_TYPE_XNOISEDUR,
    PYO_RUNTIME_TYPE_URN,
    PYO_RUNTIME_TYPE_LOGIMAP,
    PYO_RUNTIME_TYPE_PVANAL,
    PYO_RUNTIME_TYPE_PVSYNTH,
    PYO_RUNTIME_TYPE_PVTRANSPOSE,
    PYO_RUNTIME_TYPE_PVVERB,
    PYO_RUNTIME_TYPE_PVGATE,
    PYO_RUNTIME_TYPE_PVADDSYNTH,
    PYO_RUNTIME_TYPE_PVCROSS,
    PYO_RUNTIME_TYPE_PVMULT,
    PYO_RUNTIME_TYPE_PVMORPH,
    PYO_RUNTIME_TYPE_PVFILTER,
    PYO_RUNTIME_TYPE_PVDELAY,
    PYO_RUNTIME_TYPE_PVBUFFER,
    PYO_RUNTIME_TYPE_PVSHIFT,
    PYO_RUNTIME_TYPE_PVAMPMOD,
    PYO_RUNTIME_TYPE_PVFREQMOD,
    PYO_RUNTIME_TYPE_PVBUFLOOPS,
    PYO_RUNTIME_TYPE_PVBUFTABLOOPS,
    PYO_RUNTIME_TYPE_PVMIX,
    PYO_RUNTIME_TYPE_RECORD,
    PYO_RUNTIME_TYPE_CONTROLREC,
    PYO_RUNTIME_TYPE_CONTROLREAD,
    PYO_RUNTIME_TYPE_NOTEINREC,
    PYO_RUNTIME_TYPE_NOTEINREAD,
    PYO_RUNTIME_TYPE_SELECT,
    PYO_RUNTIME_TYPE_CHANGE,
    PYO_RUNTIME_TYPE_SFPLAYER,
    PYO_RUNTIME_TYPE_SFPLAY,
    PYO_RUNTIME_TYPE_SFMARKERSHUFFLER,
    PYO_RUNTIME_TYPE_SFMARKERSHUFFLE,
    PYO_RUNTIME_TYPE_SFMARKERLOOPER,
    PYO_RUNTIME_TYPE_SFMARKERLOOP,
    PYO_RUNTIME_TYPE_NEXTTRIG,
    PYO_RUNTIME_TYPE_COUNTER,
    PYO_RUNTIME_TYPE_COUNTOBJ,
    PYO_RUNTIME_TYPE_THRESH,
    PYO_RUNTIME_TYPE_PERCENT,
    PYO_RUNTIME_TYPE_TIMER,
    PYO_RUNTIME_TYPE_DENORM,
    PYO_RUNTIME_TYPE_BETWEEN,
    PYO_RUNTIME_TYPE_WGVERB,
    PYO_RUNTIME_TYPE_COMPARE,
    PYO_RUNTIME_TYPE_TRIGRANDINT,
    PYO_RUNTIME_TYPE_TRIGVAL,
    PYO_RUNTIME_TYPE_TRIGRAND,
    PYO_RUNTIME_TYPE_TRIGCHOICE,
    PYO_RUNTIME_TYPE_ITER,
    PYO_RUNTIME_TYPE_TRIGENV,
    PYO_RUNTIME_TYPE_TRIGLINSEG,
    PYO_RUNTIME_TYPE_TRIGEXPSEG,
    PYO_RUNTIME_TYPE_TRIGFUNC,
    PYO_RUNTIME_TYPE_TRIGXNOISE,
    PYO_RUNTIME_TYPE_TRIGXNOISEMIDI,
    PYO_RUNTIME_TYPE_PRINT,
    PYO_RUNTIME_TYPE_SNAP,
    PYO_RUNTIME_TYPE_INTERP,
    PYO_RUNTIME_TYPE_SAMPHOLD,
    PYO_RUNTIME_TYPE_DBTOA,
    PYO_RUNTIME_TYPE_ATODB,
    PYO_RUNTIME_TYPE_SCALE,
    PYO_RUNTIME_TYPE_CENTSTOTRANSPO,
    PYO_RUNTIME_TYPE_TRANSPOTOCENTS,
    PYO_RUNTIME_TYPE_MTOF,
    PYO_RUNTIME_TYPE_FTOM,
    PYO_RUNTIME_TYPE_MTOT,
    PYO_RUNTIME_TYPE_TRACKHOLD,
    PYO_RUNTIME_TYPE_STREVERB,
    PYO_RUNTIME_TYPE_STREV,
    PYO_RUNTIME_TYPE_RESAMPLE,
    PYO_RUNTIME_TYPE_HARMTABLE,
    PYO_RUNTIME_TYPE_CHEBYTABLE,
    PYO_RUNTIME_TYPE_HANNTABLE,
    PYO_RUNTIME_TYPE_SINCTABLE,
    PYO_RUNTIME_TYPE_WINTABLE,
    PYO_RUNTIME_TYPE_PARATABLE,
    PYO_RUNTIME_TYPE_LINTABLE,
    PYO_RUNTIME_TYPE_LOGTABLE,
    PYO_RUNTIME_TYPE_COSLOGTABLE,
    PYO_RUNTIME_TYPE_COSTABLE,
    PYO_RUNTIME_TYPE_CURVETABLE,
    PYO_RUNTIME_TYPE_EXPTABLE,
    PYO_RUNTIME_TYPE_SNDTABLE,
    PYO_RUNTIME_TYPE_DATATABLE,
    PYO_RUNTIME_TYPE_NEWTABLE,
    PYO_RUNTIME_TYPE_TABLEREC,
    PYO_RUNTIME_TYPE_TABLEWRITE,
    PYO_RUNTIME_TYPE_TABLERECTIMESTREAM,
    PYO_RUNTIME_TYPE_TABLEMORPH,
    PYO_RUNTIME_TYPE_TRIGTABLEREC,
    PYO_RUNTIME_TYPE_TRIGTABLERECTIMESTREAM,
    PYO_RUNTIME_TYPE_TABLEPUT,
    PYO_RUNTIME_TYPE_NEWMATRIX,
    PYO_RUNTIME_TYPE_MATRIXREC,
    PYO_RUNTIME_TYPE_MATRIXRECLOOP,
    PYO_RUNTIME_TYPE_MATRIXMORPH,
    PYO_RUNTIME_TYPE_ATANTABLE,
    PYO_RUNTIME_TYPE_PADSYNTHTABLE,
    PYO_RUNTIME_TYPE_SHAREDTABLE,
    PYO_RUNTIME_TYPE_COUNT
} PyoRuntimeTypeId;

typedef struct
{
    Server *servers[MAX_NBR_SERVER];
    int current_server_id;
    int rnd_objs_count[PYO_NUM_RND_OBJS];
    uint32_t rand_seed;
    PyTypeObject *runtime_types[PYO_RUNTIME_TYPE_COUNT];
} PyoModuleState;

PyoModuleState * PyoState_Get(void);
void PyoState_Init(PyoModuleState *state);

PyTypeObject * PyoType_GetCurrent(PyoRuntimeTypeId id);
int PyoType_SetCurrent(PyoRuntimeTypeId id, PyTypeObject *type);
PyTypeObject * PyoCreateServerType(PyObject *module);
PyTypeObject * PyoCreateSigType(PyObject *module);
PyTypeObject * PyoCreateSigToType(PyObject *module);
PyTypeObject * PyoCreateVarPortType(PyObject *module);
PyTypeObject * PyoCreateMixType(PyObject *module);
PyTypeObject * PyoCreateInputFaderType(PyObject *module);
#ifdef USE_PORTMIDI
PyTypeObject * PyoCreateMidiListenerType(PyObject *module);
PyTypeObject * PyoCreateMidiDispatcherType(PyObject *module);
#endif
#ifdef USE_OSC
PyTypeObject * PyoCreateOscListenerType(PyObject *module);
PyTypeObject * PyoCreateOscReceiveType(PyObject *module);
PyTypeObject * PyoCreateOscReceiverType(PyObject *module);
PyTypeObject * PyoCreateOscSendType(PyObject *module);
PyTypeObject * PyoCreateOscDataSendType(PyObject *module);
PyTypeObject * PyoCreateOscDataReceiveType(PyObject *module);
PyTypeObject * PyoCreateOscListReceiveType(PyObject *module);
PyTypeObject * PyoCreateOscListReceiverType(PyObject *module);
#endif
PyTypeObject * PyoCreatePatternType(PyObject *module);
PyTypeObject * PyoCreateScoreType(PyObject *module);
PyTypeObject * PyoCreateCallAfterType(PyObject *module);
PyTypeObject * PyoCreateCallAlwaysType(PyObject *module);
PyTypeObject * PyoCreateMSinType(PyObject *module);
PyTypeObject * PyoCreateMCosType(PyObject *module);
PyTypeObject * PyoCreateMTanType(PyObject *module);
PyTypeObject * PyoCreateMAbsType(PyObject *module);
PyTypeObject * PyoCreateMSqrtType(PyObject *module);
PyTypeObject * PyoCreateMLogType(PyObject *module);
PyTypeObject * PyoCreateMLog2Type(PyObject *module);
PyTypeObject * PyoCreateMLog10Type(PyObject *module);
PyTypeObject * PyoCreateMPowType(PyObject *module);
PyTypeObject * PyoCreateMAtan2Type(PyObject *module);
PyTypeObject * PyoCreateMFloorType(PyObject *module);
PyTypeObject * PyoCreateMCeilType(PyObject *module);
PyTypeObject * PyoCreateMRoundType(PyObject *module);
PyTypeObject * PyoCreateMTanhType(PyObject *module);
PyTypeObject * PyoCreateMExpType(PyObject *module);
PyTypeObject * PyoCreateMDivType(PyObject *module);
PyTypeObject * PyoCreateMSubType(PyObject *module);
PyTypeObject * PyoCreateFollowerType(PyObject *module);
PyTypeObject * PyoCreateFollower2Type(PyObject *module);
PyTypeObject * PyoCreateZCrossType(PyObject *module);
PyTypeObject * PyoCreateYinType(PyObject *module);
PyTypeObject * PyoCreateCentroidType(PyObject *module);
PyTypeObject * PyoCreateAttackDetectorType(PyObject *module);
PyTypeObject * PyoCreateScopeType(PyObject *module);
PyTypeObject * PyoCreatePeakAmpType(PyObject *module);
PyTypeObject * PyoCreateRMSType(PyObject *module);
PyTypeObject * PyoCreateChorusType(PyObject *module);
PyTypeObject * PyoCreateBandSplitterType(PyObject *module);
PyTypeObject * PyoCreateBandSplitType(PyObject *module);
PyTypeObject * PyoCreateFourBandMainType(PyObject *module);
PyTypeObject * PyoCreateFourBandType(PyObject *module);
PyTypeObject * PyoCreateMultiBandMainType(PyObject *module);
PyTypeObject * PyoCreateMultiBandType(PyObject *module);
PyTypeObject * PyoCreateCompressType(PyObject *module);
PyTypeObject * PyoCreateGateType(PyObject *module);
PyTypeObject * PyoCreateBalanceType(PyObject *module);
PyTypeObject * PyoCreateExpandType(PyObject *module);
PyTypeObject * PyoCreateConvolveType(PyObject *module);
PyTypeObject * PyoCreateIRWinSincType(PyObject *module);
PyTypeObject * PyoCreateIRPulseType(PyObject *module);
PyTypeObject * PyoCreateIRAverageType(PyObject *module);
PyTypeObject * PyoCreateIRFMType(PyObject *module);
PyTypeObject * PyoCreateDistoType(PyObject *module);
PyTypeObject * PyoCreateClipType(PyObject *module);
PyTypeObject * PyoCreateMirrorType(PyObject *module);
PyTypeObject * PyoCreateWrapType(PyObject *module);
PyTypeObject * PyoCreateDegradeType(PyObject *module);
PyTypeObject * PyoCreateDelayType(PyObject *module);
PyTypeObject * PyoCreateSDelayType(PyObject *module);
PyTypeObject * PyoCreateWaveguideType(PyObject *module);
PyTypeObject * PyoCreateAllpassWGType(PyObject *module);
PyTypeObject * PyoCreateMinType(PyObject *module);
PyTypeObject * PyoCreateMaxType(PyObject *module);
PyTypeObject * PyoCreateDelay1Type(PyObject *module);
PyTypeObject * PyoCreateSmoothDelayType(PyObject *module);
PyTypeObject * PyoCreateExprerType(PyObject *module);
PyTypeObject * PyoCreateExprType(PyObject *module);
PyTypeObject * PyoCreateFaderType(PyObject *module);
PyTypeObject * PyoCreateAdsrType(PyObject *module);
PyTypeObject * PyoCreateLinsegType(PyObject *module);
PyTypeObject * PyoCreateExpsegType(PyObject *module);
PyTypeObject * PyoCreateFFTMainType(PyObject *module);
PyTypeObject * PyoCreateFFTType(PyObject *module);
PyTypeObject * PyoCreateIFFTType(PyObject *module);
PyTypeObject *PyoCreateCarToPolMainType(PyObject *module);
PyTypeObject *PyoCreatePolToCarMainType(PyObject *module);
PyTypeObject * PyoCreateCarToPolType(PyObject *module);
PyTypeObject * PyoCreatePolToCarType(PyObject *module);
PyTypeObject * PyoCreateFrameDeltaMainType(PyObject *module);
PyTypeObject * PyoCreateFrameDeltaType(PyObject *module);
PyTypeObject * PyoCreateFrameAccumMainType(PyObject *module);
PyTypeObject * PyoCreateFrameAccumType(PyObject *module);
PyTypeObject * PyoCreateVectralMainType(PyObject *module);
PyTypeObject * PyoCreateVectralType(PyObject *module);
PyTypeObject * PyoCreateCvlVerbType(PyObject *module);
PyTypeObject * PyoCreateSpectrumType(PyObject *module);
PyTypeObject * PyoCreateIFFTMatrixType(PyObject *module);
PyTypeObject * PyoCreateBiquadType(PyObject *module);
PyTypeObject * PyoCreateBiquadxType(PyObject *module);
PyTypeObject * PyoCreateBiquadaType(PyObject *module);
PyTypeObject * PyoCreateEQType(PyObject *module);
PyTypeObject * PyoCreatePortType(PyObject *module);
PyTypeObject * PyoCreateToneType(PyObject *module);
PyTypeObject * PyoCreateAtoneType(PyObject *module);
PyTypeObject * PyoCreateDCBlockType(PyObject *module);
PyTypeObject * PyoCreateAllpassType(PyObject *module);
PyTypeObject * PyoCreateAllpass2Type(PyObject *module);
PyTypeObject * PyoCreatePhaserType(PyObject *module);
PyTypeObject * PyoCreateVocoderType(PyObject *module);
PyTypeObject * PyoCreateSVFType(PyObject *module);
PyTypeObject * PyoCreateSVF2Type(PyObject *module);
PyTypeObject * PyoCreateAverageType(PyObject *module);
PyTypeObject * PyoCreateResonType(PyObject *module);
PyTypeObject * PyoCreateResonxType(PyObject *module);
PyTypeObject * PyoCreateButLPType(PyObject *module);
PyTypeObject * PyoCreateButHPType(PyObject *module);
PyTypeObject * PyoCreateButBPType(PyObject *module);
PyTypeObject * PyoCreateButBRType(PyObject *module);
PyTypeObject * PyoCreateComplexResType(PyObject *module);
PyTypeObject * PyoCreateMoogLPType(PyObject *module);
PyTypeObject * PyoCreateFreeverbType(PyObject *module);
PyTypeObject * PyoCreateGranulatorType(PyObject *module);
PyTypeObject * PyoCreateLooperType(PyObject *module);
PyTypeObject * PyoCreateLooperTimeStreamType(PyObject *module);
PyTypeObject * PyoCreateGranuleType(PyObject *module);
PyTypeObject * PyoCreateMainParticleType(PyObject *module);
PyTypeObject * PyoCreateParticleType(PyObject *module);
PyTypeObject * PyoCreateMainParticle2Type(PyObject *module);
PyTypeObject * PyoCreateParticle2Type(PyObject *module);
PyTypeObject * PyoCreateHarmonizerType(PyObject *module);
PyTypeObject * PyoCreateHilbertMainType(PyObject *module);
PyTypeObject * PyoCreateHilbertType(PyObject *module);
PyTypeObject * PyoCreateInputType(PyObject *module);
PyTypeObject * PyoCreateLFOType(PyObject *module);
PyTypeObject * PyoCreateHRTFDataType(PyObject *module);
PyTypeObject * PyoCreateHRTFSpatterType(PyObject *module);
PyTypeObject * PyoCreateHRTFType(PyObject *module);
PyTypeObject * PyoCreateBinauralerType(PyObject *module);
PyTypeObject * PyoCreateBinauralType(PyObject *module);
PyTypeObject * PyoCreateMatrixPointerType(PyObject *module);
PyTypeObject * PyoCreateTrigType(PyObject *module);
PyTypeObject * PyoCreateMetroType(PyObject *module);
PyTypeObject * PyoCreateSeqerType(PyObject *module);
PyTypeObject * PyoCreateSeqType(PyObject *module);
PyTypeObject * PyoCreateClouderType(PyObject *module);
PyTypeObject * PyoCreateCloudType(PyObject *module);
PyTypeObject * PyoCreateBeaterType(PyObject *module);
PyTypeObject * PyoCreateBeatType(PyObject *module);
PyTypeObject * PyoCreateBeatTapStreamType(PyObject *module);
PyTypeObject * PyoCreateBeatAmpStreamType(PyObject *module);
PyTypeObject * PyoCreateBeatDurStreamType(PyObject *module);
PyTypeObject * PyoCreateBeatEndStreamType(PyObject *module);
PyTypeObject * PyoCreateTrigBursterType(PyObject *module);
PyTypeObject * PyoCreateTrigBurstType(PyObject *module);
PyTypeObject * PyoCreateTrigBurstTapStreamType(PyObject *module);
PyTypeObject * PyoCreateTrigBurstAmpStreamType(PyObject *module);
PyTypeObject * PyoCreateTrigBurstDurStreamType(PyObject *module);
PyTypeObject * PyoCreateTrigBurstEndStreamType(PyObject *module);
PyTypeObject * PyoCreateMidictlType(PyObject *module);
PyTypeObject * PyoCreateCtlScanType(PyObject *module);
PyTypeObject * PyoCreateCtlScan2Type(PyObject *module);
PyTypeObject * PyoCreateMidiNoteType(PyObject *module);
PyTypeObject * PyoCreateNoteinType(PyObject *module);
PyTypeObject * PyoCreateNoteinTrigType(PyObject *module);
PyTypeObject * PyoCreateBendinType(PyObject *module);
PyTypeObject * PyoCreateTouchinType(PyObject *module);
PyTypeObject * PyoCreatePrograminType(PyObject *module);
PyTypeObject * PyoCreateMidiAdsrType(PyObject *module);
PyTypeObject * PyoCreateMidiDelAdsrType(PyObject *module);
PyTypeObject * PyoCreateRawMidiType(PyObject *module);
PyTypeObject * PyoCreateMidiLinsegType(PyObject *module);
PyTypeObject * PyoCreateMMLMainType(PyObject *module);
PyTypeObject * PyoCreateMMLType(PyObject *module);
PyTypeObject * PyoCreateMMLFreqStreamType(PyObject *module);
PyTypeObject * PyoCreateMMLAmpStreamType(PyObject *module);
PyTypeObject * PyoCreateMMLDurStreamType(PyObject *module);
PyTypeObject * PyoCreateMMLEndStreamType(PyObject *module);
PyTypeObject * PyoCreateMMLXStreamType(PyObject *module);
PyTypeObject * PyoCreateMMLYStreamType(PyObject *module);
PyTypeObject * PyoCreateMMLZStreamType(PyObject *module);
PyTypeObject * PyoCreateNoiseType(PyObject *module);
PyTypeObject * PyoCreatePinkNoiseType(PyObject *module);
PyTypeObject * PyoCreateBrownNoiseType(PyObject *module);
PyTypeObject * PyoCreateOscBankType(PyObject *module);
PyTypeObject * PyoCreateSineType(PyObject *module);
PyTypeObject * PyoCreateFastSineType(PyObject *module);
PyTypeObject * PyoCreateSineLoopType(PyObject *module);
PyTypeObject * PyoCreateFmType(PyObject *module);
PyTypeObject * PyoCreateCrossFmType(PyObject *module);
PyTypeObject * PyoCreateBlitType(PyObject *module);
PyTypeObject * PyoCreateRosslerType(PyObject *module);
PyTypeObject * PyoCreateRosslerAltType(PyObject *module);
PyTypeObject * PyoCreateLorenzType(PyObject *module);
PyTypeObject * PyoCreateLorenzAltType(PyObject *module);
PyTypeObject * PyoCreateChenLeeType(PyObject *module);
PyTypeObject * PyoCreateChenLeeAltType(PyObject *module);
PyTypeObject * PyoCreatePhasorType(PyObject *module);
PyTypeObject * PyoCreatePointerType(PyObject *module);
PyTypeObject * PyoCreatePointer2Type(PyObject *module);
PyTypeObject * PyoCreateTableIndexType(PyObject *module);
PyTypeObject * PyoCreateLookupType(PyObject *module);
PyTypeObject * PyoCreatePulsarType(PyObject *module);
PyTypeObject * PyoCreateTableReadType(PyObject *module);
PyTypeObject * PyoCreateOscType(PyObject *module);
PyTypeObject * PyoCreateOscLoopType(PyObject *module);
PyTypeObject * PyoCreateOscTrigType(PyObject *module);
PyTypeObject * PyoCreateSumOscType(PyObject *module);
PyTypeObject * PyoCreateSuperSawType(PyObject *module);
PyTypeObject * PyoCreateRCOscType(PyObject *module);
PyTypeObject * PyoCreateTableScaleType(PyObject *module);
PyTypeObject * PyoCreateTableFillType(PyObject *module);
PyTypeObject * PyoCreateTableScanType(PyObject *module);
PyTypeObject * PyoCreatePannerType(PyObject *module);
PyTypeObject * PyoCreatePanType(PyObject *module);
PyTypeObject * PyoCreateSPannerType(PyObject *module);
PyTypeObject * PyoCreateSPanType(PyObject *module);
PyTypeObject * PyoCreateSwitcherType(PyObject *module);
PyTypeObject * PyoCreateSwitchType(PyObject *module);
PyTypeObject * PyoCreateVoiceManagerType(PyObject *module);
PyTypeObject * PyoCreateMixerType(PyObject *module);
PyTypeObject * PyoCreateMixerVoiceType(PyObject *module);
PyTypeObject * PyoCreateSelectorType(PyObject *module);
PyTypeObject * PyoCreateRandiType(PyObject *module);
PyTypeObject * PyoCreateRandhType(PyObject *module);
PyTypeObject * PyoCreateRandDurType(PyObject *module);
PyTypeObject * PyoCreateChoiceType(PyObject *module);
PyTypeObject * PyoCreateRandIntType(PyObject *module);
PyTypeObject * PyoCreateXnoiseType(PyObject *module);
PyTypeObject * PyoCreateXnoiseMidiType(PyObject *module);
PyTypeObject * PyoCreateXnoiseDurType(PyObject *module);
PyTypeObject * PyoCreateUrnType(PyObject *module);
PyTypeObject * PyoCreateLogiMapType(PyObject *module);
PyTypeObject * PyoCreatePVAnalType(PyObject *module);
PyTypeObject * PyoCreatePVSynthType(PyObject *module);
PyTypeObject * PyoCreatePVTransposeType(PyObject *module);
PyTypeObject * PyoCreatePVVerbType(PyObject *module);
PyTypeObject * PyoCreatePVGateType(PyObject *module);
PyTypeObject * PyoCreatePVAddSynthType(PyObject *module);
PyTypeObject * PyoCreatePVCrossType(PyObject *module);
PyTypeObject * PyoCreatePVMultType(PyObject *module);
PyTypeObject * PyoCreatePVMorphType(PyObject *module);
PyTypeObject * PyoCreatePVFilterType(PyObject *module);
PyTypeObject * PyoCreatePVDelayType(PyObject *module);
PyTypeObject * PyoCreatePVBufferType(PyObject *module);
PyTypeObject * PyoCreatePVShiftType(PyObject *module);
PyTypeObject * PyoCreatePVAmpModType(PyObject *module);
PyTypeObject * PyoCreatePVFreqModType(PyObject *module);
PyTypeObject * PyoCreatePVBufLoopsType(PyObject *module);
PyTypeObject * PyoCreatePVBufTabLoopsType(PyObject *module);
PyTypeObject * PyoCreatePVMixType(PyObject *module);
PyTypeObject * PyoCreateRecordType(PyObject *module);
PyTypeObject * PyoCreateControlRecType(PyObject *module);
PyTypeObject * PyoCreateControlReadType(PyObject *module);
PyTypeObject * PyoCreateNoteinRecType(PyObject *module);
PyTypeObject * PyoCreateNoteinReadType(PyObject *module);
PyTypeObject * PyoCreateSelectType(PyObject *module);
PyTypeObject * PyoCreateChangeType(PyObject *module);
PyTypeObject * PyoCreateSfPlayerType(PyObject *module);
PyTypeObject * PyoCreateSfPlayType(PyObject *module);
PyTypeObject * PyoCreateSfMarkerShufflerType(PyObject *module);
PyTypeObject * PyoCreateSfMarkerShuffleType(PyObject *module);
PyTypeObject * PyoCreateSfMarkerLooperType(PyObject *module);
PyTypeObject * PyoCreateSfMarkerLoopType(PyObject *module);
PyTypeObject * PyoCreateNextTrigType(PyObject *module);
PyTypeObject * PyoCreateCounterType(PyObject *module);
PyTypeObject * PyoCreateCountType(PyObject *module);
PyTypeObject * PyoCreateThreshType(PyObject *module);
PyTypeObject * PyoCreatePercentType(PyObject *module);
PyTypeObject * PyoCreateTimerType(PyObject *module);
PyTypeObject * PyoCreateDenormType(PyObject *module);
PyTypeObject * PyoCreateBetweenType(PyObject *module);
PyTypeObject * PyoCreateWGVerbType(PyObject *module);
PyTypeObject * PyoCreateCompareType(PyObject *module);
PyTypeObject * PyoCreateTrigRandIntType(PyObject *module);
PyTypeObject * PyoCreateTrigValType(PyObject *module);
PyTypeObject * PyoCreateTrigRandType(PyObject *module);
PyTypeObject * PyoCreateTrigChoiceType(PyObject *module);
PyTypeObject * PyoCreateIterType(PyObject *module);
PyTypeObject * PyoCreateTrigEnvType(PyObject *module);
PyTypeObject * PyoCreateTrigLinsegType(PyObject *module);
PyTypeObject * PyoCreateTrigExpsegType(PyObject *module);
PyTypeObject * PyoCreateTrigFuncType(PyObject *module);
PyTypeObject * PyoCreateTrigXnoiseType(PyObject *module);
PyTypeObject * PyoCreateTrigXnoiseMidiType(PyObject *module);
PyTypeObject * PyoCreatePrintType(PyObject *module);
PyTypeObject * PyoCreateSnapType(PyObject *module);
PyTypeObject * PyoCreateInterpType(PyObject *module);
PyTypeObject * PyoCreateSampHoldType(PyObject *module);
PyTypeObject * PyoCreateDBToAType(PyObject *module);
PyTypeObject * PyoCreateAToDBType(PyObject *module);
PyTypeObject * PyoCreateScaleType(PyObject *module);
PyTypeObject * PyoCreateCentsToTranspoType(PyObject *module);
PyTypeObject * PyoCreateTranspoToCentsType(PyObject *module);
PyTypeObject * PyoCreateMToFType(PyObject *module);
PyTypeObject * PyoCreateFToMType(PyObject *module);
PyTypeObject * PyoCreateMToTType(PyObject *module);
PyTypeObject * PyoCreateTrackHoldType(PyObject *module);
PyTypeObject * PyoCreateSTReverbType(PyObject *module);
PyTypeObject * PyoCreateSTRevType(PyObject *module);
PyTypeObject * PyoCreateResampleType(PyObject *module);

PyTypeObject * PyoCreateHarmTableType(PyObject *module);
PyTypeObject * PyoCreateChebyTableType(PyObject *module);
PyTypeObject * PyoCreateHannTableType(PyObject *module);
PyTypeObject * PyoCreateSincTableType(PyObject *module);
PyTypeObject * PyoCreateWinTableType(PyObject *module);
PyTypeObject * PyoCreateParaTableType(PyObject *module);
PyTypeObject * PyoCreateLinTableType(PyObject *module);
PyTypeObject * PyoCreateLogTableType(PyObject *module);
PyTypeObject * PyoCreateCosLogTableType(PyObject *module);
PyTypeObject * PyoCreateCosTableType(PyObject *module);
PyTypeObject * PyoCreateCurveTableType(PyObject *module);
PyTypeObject * PyoCreateExpTableType(PyObject *module);
PyTypeObject * PyoCreateSndTableType(PyObject *module);
PyTypeObject * PyoCreateDataTableType(PyObject *module);
PyTypeObject * PyoCreateNewTableType(PyObject *module);
PyTypeObject * PyoCreateTableRecType(PyObject *module);
PyTypeObject * PyoCreateTableWriteType(PyObject *module);
PyTypeObject * PyoCreateTableRecTimeStreamType(PyObject *module);
PyTypeObject * PyoCreateTableMorphType(PyObject *module);
PyTypeObject * PyoCreateTrigTableRecType(PyObject *module);
PyTypeObject * PyoCreateTrigTableRecTimeStreamType(PyObject *module);
PyTypeObject * PyoCreateTablePutType(PyObject *module);
PyTypeObject * PyoCreateNewMatrixType(PyObject *module);
PyTypeObject * PyoCreateMatrixRecType(PyObject *module);
PyTypeObject * PyoCreateMatrixRecLoopType(PyObject *module);
PyTypeObject * PyoCreateMatrixMorphType(PyObject *module);
PyTypeObject * PyoCreateAtanTableType(PyObject *module);
PyTypeObject * PyoCreatePadSynthTableType(PyObject *module);
PyTypeObject * PyoCreateSharedTableType(PyObject *module);

typedef Py_ssize_t T_SIZE_T;

#ifndef __MYFLT_DEF
#define __MYFLT_DEF

#ifndef USE_DOUBLE
#define LIB_BASE_NAME "_pyo"
#define MYFLT float
#define FLOAT_VALUE f
#define TYPE_F "f"
#define TYPE_F_I "f|i"
#define TYPE_F_N "f|n"
#define TYPE__IF "|if"
#define TYPE__FF "|ff"
#define TYPE__IFF "|iff"
#define TYPE__FII "|fii"
#define TYPE__FIN "|fin"
#define TYPE_F_II "f|ii"
#define TYPE__FFF "|fff"
#define TYPE_F_FFF "f|fff"
#define TYPE_O_FIFFI "O|fiffi"
#define TYPE_O_F "O|f"
#define TYPE_O_O "O|O"
#define TYPE_O_FO "O|fO"
#define TYPE_O_OIF "O|Oif"
#define TYPE__OF "|Of"
#define TYPE_O_FOO "O|fOO"
#define TYPE_O_FIOO "O|fiOO"
#define TYPE_I_FFOO "i|ffOO"
#define TYPE_I_FFFOO "i|fffOO"
#define TYPE_I_FFFIOO "i|fffiOO"
#define TYPE_O_IF "O|if"
#define TYPE_O_IFS "O|ifs"
#define TYPE_S_IFF "s|iff"
#define TYPE_P_IFF "s#|iff"
#define TYPE_S_FIFF "s|fiff"
#define TYPE_P_FIFF "s#|fiff"
#define TYPE_S_FFIFF "s|ffiff"
#define TYPE_P_FFIFF "s#|ffiff"
#define TYPE_S__OIFI "s|Oifi"
#define TYPE_P__OIFI "s#|Oifi"
#define TYPE__FFFOO "|fffOO"
#define TYPE__FFFIOO "|fffiOO"
#define TYPE__FFFFFOO "|fffffOO"
#define TYPE__FFFFFF "|ffffff"
#define TYPE_O_FFFFOO "O|ffffOO"
#define TYPE_O_FFFFFOO "O|fffffOO"
#define TYPE_O_FFFFFFOO "O|ffffffOO"
#define TYPE_OO_F "OO|f"
#define TYPE_OO_FI "OO|fi"
#define TYPE_OO_IF "OO|if"
#define TYPE_OOO_F "OOO|f"
#define TYPE_OOO_FI "OOO|fi"
#define TYPE_OO_OF "OO|Of"
#define TYPE_OOO_FFFFII "OOO|ffffii"
#define TYPE_O_FFFFII "O|ffffii"
#define TYPE_F_O "f|O"
#define TYPE_F_OF "f|Of"
#define TYPE__OFFI "|Offi"
#define TYPE__OFFN "|Offn"
#define TYPE__OFII "|Ofii"
#define TYPE__OFIN "|Ofin"
#define TYPE__OFIOO "|OfiOO"
#define TYPE__OOFOO "|OOfOO"
#define TYPE__FIIOO "|fiiOO"
#define TYPE_O_OFOO "O|OfOO"
#define TYPE_O_OOOOFF "O|OOOOff"
#define TYPE_O_IFFO "O|iffO"
#define TYPE_O_OOIF "O|OOif"
#define TYPE_O_FFFFIOO "O|ffffiOO"
#define TYPE_OO_FOO "OO|fOO"
#define TYPE_OO_FFOO "OO|ffOO"
#define TYPE_O_IFIOO "O|ifiOO"
#define TYPE_O_OFOOOO "O|OfOOOO"
#define TYPE_O_OOFOO "O|OOfOO"
#define TYPE_O_OOFFOO "O|OOffOO"
#define TYPE_O_OOOFOO "O|OOOfOO"
#define TYPE_OO_OOOIFOO "OO|OOOifOO"
#define TYPE__FFFFIFI "|ffffifi"
#define TYPE__FFFFIFN "|ffffifn"


#define MYSQRT sqrtf
#define MYLOG logf
#define MYLOG2 log2f
#define MYLOG10 log10f
#define MYCOS cosf
#define MYSIN sinf
#define MYTAN tanf
#define MYPOW powf
#define MYFABS fabsf
#define MYFMOD fmodf
#define MYFLOOR floorf
#define MYCEIL ceilf
#define MYTANH tanhf
#define MYATAN atanf
#define MYATAN2 atan2f
#define MYEXP expf
#define MYROUND roundf

#else
#define LIB_BASE_NAME "_pyo64"
#define MYFLT double
#define FLOAT_VALUE d
#define TYPE_F "d"
#define TYPE_F_I "d|i"
#define TYPE_F_N "d|n"
#define TYPE__IF "|id"
#define TYPE__FF "|dd"
#define TYPE__IFF "|idd"
#define TYPE__FII "|dii"
#define TYPE__FIN "|din"
#define TYPE_F_II "d|ii"
#define TYPE__FFF "|ddd"
#define TYPE_F_FFF "d|ddd"
#define TYPE_O_FIFFI "O|diddi"
#define TYPE_O_F "O|d"
#define TYPE_O_O "O|O"
#define TYPE_O_FO "O|dO"
#define TYPE_O_OIF "O|Oid"
#define TYPE__OF "|Od"
#define TYPE_O_FOO "O|dOO"
#define TYPE_O_FIOO "O|diOO"
#define TYPE_I_FFOO "i|ddOO"
#define TYPE_I_FFFOO "i|dddOO"
#define TYPE_I_FFFIOO "i|dddiOO"
#define TYPE_O_IF "O|id"
#define TYPE_O_IFS "O|ids"
#define TYPE_S_IFF "s|idd"
#define TYPE_P_IFF "s#|idd"
#define TYPE_S_FIFF "s|didd"
#define TYPE_P_FIFF "s#|didd"
#define TYPE_S_FFIFF "s|ddidd"
#define TYPE_P_FFIFF "s#|ddidd"
#define TYPE_S__OIFI "s|Oidi"
#define TYPE_P__OIFI "s#|Oidi"
#define TYPE__FFFOO "|dddOO"
#define TYPE__FFFIOO "|dddiOO"
#define TYPE__FFFFFOO "|dddddOO"
#define TYPE__FFFFFF "|dddddd"
#define TYPE_O_FFFFOO "O|ddddOO"
#define TYPE_O_FFFFFOO "O|dddddOO"
#define TYPE_O_FFFFFFOO "O|ddddddOO"
#define TYPE_OO_F "OO|d"
#define TYPE_OO_FI "OO|di"
#define TYPE_OO_IF "OO|id"
#define TYPE_OOO_F "OOO|d"
#define TYPE_OOO_FI "OOO|di"
#define TYPE_OO_OF "OO|Od"
#define TYPE_OOO_FFFFII "OOO|ddddii"
#define TYPE_O_FFFFII "O|ddddii"
#define TYPE_F_O "d|O"
#define TYPE_F_OF "d|Od"
#define TYPE__OFFI "|Oddi"
#define TYPE__OFFN "|Oddn"
#define TYPE__OFII "|Odii"
#define TYPE__OFIN "|Odin"
#define TYPE__OFIOO "|OdiOO"
#define TYPE__OOFOO "|OOdOO"
#define TYPE__FIIOO "|diiOO"
#define TYPE_O_OFOO "O|OdOO"
#define TYPE_O_OOOOFF "O|OOOOdd"
#define TYPE_O_IFFO "O|iddO"
#define TYPE_O_OOIF "O|OOid"
#define TYPE_O_FFFFIOO "O|ddddiOO"
#define TYPE_OO_FOO "OO|dOO"
#define TYPE_OO_FFOO "OO|ddOO"
#define TYPE_O_IFIOO "O|idiOO"
#define TYPE_O_OFOOOO "O|OdOOOO"
#define TYPE_O_OOFOO "O|OOdOO"
#define TYPE_O_OOFFOO "O|OOddOO"
#define TYPE_O_OOOFOO "O|OOOdOO"
#define TYPE_OO_OOOIFOO "OO|OOOidOO"
#define TYPE__FFFFIFI "|ddddidi"
#define TYPE__FFFFIFN "|ddddidn"


#define MYSQRT sqrt
#define MYLOG log
#define MYLOG2 log2
#define MYLOG10 log10
#define MYCOS cos
#define MYSIN sin
#define MYTAN tan
#define MYPOW pow
#define MYFABS fabs
#define MYFMOD fmod
#define MYFLOOR floor
#define MYCEIL ceil
#define MYTANH tanh
#define MYATAN atan
#define MYATAN2 atan2
#define MYEXP exp
#define MYROUND round

#endif // USE_DOUBLE
#endif // __MYFLT_DEF

#ifdef COMPILE_EXTERNALS
#include "externalmodule.h"
#endif

/* Constants */
#define E M_E
#define PI M_PI
#define TWOPI (2 * M_PI)

#define PYO_RAND_MAX 4294967295u

/* random uniform (0.0 -> 1.0) */
#define RANDOM_UNIFORM (pyorand()/((MYFLT)(PYO_RAND_MAX)+1))

/* random objects identifier */
#define BEATER_ID 0
#define CLOUD_ID 1
#define RANDI_ID 2
#define RANDH_ID 3
#define CHOICE_ID 4
#define RANDINT_ID 5
#define RANDDUR_ID 6
#define XNOISE_ID 7
#define XNOISEMIDI_ID 8
#define TRIGRANDINT_ID 9
#define TRIGRAND_ID 10
#define TRIGCHOICE_ID 11
#define TRIGXNOISE_ID 12
#define TRIGXNOISEMIDI_ID 13
#define PERCENT_ID 14
#define DENORM_ID 15
#define NOISE_ID 16
#define PINKNOISE_ID 17
#define BROWNNOISE_ID 18
#define LFO_ID 19
#define OSCBANK_ID 20
#define SFMARKERSHUFFLER_ID 21
#define SFMARKERLOOPER_ID 22
#define GRANULATOR_ID 23
#define FREEVERB_ID 24
#define XNOISEDUR_ID 25
#define URN_ID 26
#define GRANULE_ID 27
#define MAINPARTICLE_ID 28
/* Do not forget to modify Server_generateSeed function */

/* Shared binding callback signature. */
#define PYO_AUDIO_CALLBACK(func) ((void (*)(void *))(func))

#define pyo_GC_UNTRACK(self) \
    if (PyObject_GC_IsTracked((PyObject *)(self))) \
        PyObject_GC_UnTrack((PyObject *)(self)); \

#define PYO_CALL_METHOD(obj, method, fmt, ...) \
    do { \
        PyObject *_tmp = PyObject_CallMethod((PyObject *)(obj), (method), (fmt), ##__VA_ARGS__); \
        if (_tmp == NULL) { \
            PyErr_Print(); \
        } \
        else { \
            Py_DECREF(_tmp); \
        } \
    } while (0)

#define PYO_CALL_METHOD_RET(obj, method, fmt, ...) \
    PyObject_CallMethod((PyObject *)(obj), (method), (fmt), ##__VA_ARGS__)

#define PYO_CALL_METHOD_OR_RETURN_NULL(self, obj, method, fmt, ...) \
    do { \
        PyObject *_tmp = PyObject_CallMethod((PyObject *)(obj), (method), (fmt), ##__VA_ARGS__); \
        if (_tmp == NULL) { \
            Py_DECREF(self); \
            return NULL; \
        } \
        Py_DECREF(_tmp); \
    } while (0)

#define PYO_CALL_METHOD_O_OR_RETURN_NULL(self, method, arg) \
    PYO_CALL_METHOD_OR_RETURN_NULL((self), (self), (method), "O", (arg))

#define PYO_ADD_STREAM_OR_RETURN_NULL(self) \
    PYO_CALL_METHOD_OR_RETURN_NULL((self), (self)->server, "addStream", "O", (self)->stream)

#define ASSERT_ARG_NOT_NULL \
    if (arg == NULL) { \
        Py_RETURN_NONE; \
    }

/* GETS & SETS */
#define GET_SERVER \
    if (self->server == NULL) { \
        PyErr_SetString(PyExc_TypeError, "No server founded!"); \
        return PyLong_FromLong(-1); \
    } \
    Py_INCREF(self->server); \
    return self->server;

#define GET_STREAM \
    if (self->stream == NULL) { \
        PyErr_SetString(PyExc_TypeError, "No stream founded!"); \
        return PyLong_FromLong(-1); \
    } \
    Py_INCREF(self->stream); \
    return (PyObject *)self->stream;

#define GET_TRIGGER_STREAM \
    if (self->trig_stream == NULL) { \
        PyErr_SetString(PyExc_TypeError, "No trigger stream founded!"); \
        return PyLong_FromLong(-1); \
    } \
    Py_INCREF(self->trig_stream); \
    return (PyObject *)self->trig_stream;

#define GET_TABLE_STREAM \
    if (self->tablestream == NULL) { \
        PyErr_SetString(PyExc_TypeError, "No table stream founded!"); \
        return PyLong_FromLong(-1); \
    } \
    TableStream_setOwner(self->tablestream, (PyObject *)self); \
    Py_INCREF(self->tablestream); \
    return (PyObject *)self->tablestream; \

#define GET_MATRIX_STREAM \
    if (self->matrixstream == NULL) { \
        PyErr_SetString(PyExc_TypeError, "No matrix stream founded!"); \
        return PyLong_FromLong(-1); \
    } \
    Py_INCREF(self->matrixstream); \
    return (PyObject *)self->matrixstream; \

/* Multiply, Add, inplace_multiply & inplace_add */
#define MULTIPLY \
    Dummy *dummy; \
    MAKE_NEW_DUMMY(dummy, PyoType_GetCurrent(PYO_RUNTIME_TYPE_DUMMY), NULL); \
    PyObject *initialization = Dummy_initialize(dummy); \
    if (!initialization) \
    { \
        Py_DECREF(dummy); \
        return NULL; \
    } \
    Py_DECREF(initialization); \
    PYO_CALL_METHOD_O_OR_RETURN_NULL(dummy, "setMul", arg); \
    PYO_CALL_METHOD_O_OR_RETURN_NULL(dummy, "setInput", self); \
    Py_INCREF(dummy); \
    return (PyObject *)dummy;

#define INPLACE_MULTIPLY \
    PYO_CALL_METHOD((PyObject *)self, "setMul", "O", arg); \
    Py_INCREF(self); \
    return (PyObject *)self;

#define ADD \
    Dummy *dummy; \
    MAKE_NEW_DUMMY(dummy, PyoType_GetCurrent(PYO_RUNTIME_TYPE_DUMMY), NULL); \
    PyObject *initialization = Dummy_initialize(dummy); \
    if (!initialization) \
    { \
        Py_DECREF(dummy); \
        return NULL; \
    } \
    Py_DECREF(initialization); \
    PYO_CALL_METHOD_O_OR_RETURN_NULL(dummy, "setAdd", arg); \
    PYO_CALL_METHOD_O_OR_RETURN_NULL(dummy, "setInput", self); \
    Py_INCREF(dummy); \
    return (PyObject *)dummy;

#define INPLACE_ADD \
    PYO_CALL_METHOD((PyObject *)self, "setAdd", "O", arg); \
    Py_INCREF(self); \
    return (PyObject *)self;

#define SUB \
    Dummy *dummy; \
    MAKE_NEW_DUMMY(dummy, PyoType_GetCurrent(PYO_RUNTIME_TYPE_DUMMY), NULL); \
    PyObject *initialization = Dummy_initialize(dummy); \
    if (!initialization) \
    { \
        Py_DECREF(dummy); \
        return NULL; \
    } \
    Py_DECREF(initialization); \
    PYO_CALL_METHOD_O_OR_RETURN_NULL(dummy, "setSub", arg); \
    PYO_CALL_METHOD_O_OR_RETURN_NULL(dummy, "setInput", self); \
    Py_INCREF(dummy); \
    return (PyObject *)dummy;

#define INPLACE_SUB \
    PYO_CALL_METHOD((PyObject *)self, "setSub", "O", arg); \
    Py_INCREF(self); \
    return (PyObject *)self;

#define DIV \
    Dummy *dummy; \
    MAKE_NEW_DUMMY(dummy, PyoType_GetCurrent(PYO_RUNTIME_TYPE_DUMMY), NULL); \
    PyObject *initialization = Dummy_initialize(dummy); \
    if (!initialization) \
    { \
        Py_DECREF(dummy); \
        return NULL; \
    } \
    Py_DECREF(initialization); \
    PYO_CALL_METHOD_O_OR_RETURN_NULL(dummy, "setDiv", arg); \
    PYO_CALL_METHOD_O_OR_RETURN_NULL(dummy, "setInput", self); \
    Py_INCREF(dummy); \
    return (PyObject *)dummy;

#define INPLACE_DIV \
    PYO_CALL_METHOD((PyObject *)self, "setDiv", "O", arg); \
    Py_INCREF(self); \
    return (PyObject *)self;

#endif // _PYOMODULE_H
