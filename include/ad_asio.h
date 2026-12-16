/* Native ASIO host adapter; hardware ownership and processing live in asig. */
#ifndef PYO_AD_ASIO_H
#define PYO_AD_ASIO_H

#include "servermodule.h"

int Server_asio_init(Server *self);
int Server_asio_deinit(Server *self);
int Server_asio_start(Server *self);
int Server_asio_stop(Server *self);
int Server_asio_in_callback(Server *self);
PyObject *Server_getAsioInfo(Server *self, PyObject *unused);
PyObject *Server_asioControlPanel(Server *self, PyObject *unused);
PyObject *pyo_asio_devices(PyObject *module, PyObject *unused);

#endif // PYO_AD_ASIO_H
