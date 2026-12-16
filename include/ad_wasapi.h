/* Native WASAPI host adapter; device processing and COM ownership live in asig. */
#ifndef PYO_AD_WASAPI_H
#define PYO_AD_WASAPI_H

#include "servermodule.h"

int Server_wasapi_init(Server *self);
int Server_wasapi_deinit(Server *self);
int Server_wasapi_start(Server *self);
int Server_wasapi_stop(Server *self);
int Server_wasapi_in_callback(Server *self);
PyObject *Server_getWasapiInfo(Server *self, PyObject *unused);
PyObject *pyo_wasapi_devices(PyObject *module, PyObject *unused);

#endif // PYO_AD_WASAPI_H
