/* PulseAudio host adapter; DSP and device processing live in asig. */
#ifndef PYO_AD_PULSE_H
#define PYO_AD_PULSE_H

#include "servermodule.h"

int Server_pulse_init(Server *self);
int Server_pulse_deinit(Server *self);
int Server_pulse_start(Server *self);
int Server_pulse_stop(Server *self);

#endif // PYO_AD_PULSE_H
