#ifndef PYO_EXTERNALMODULE_H
#define PYO_EXTERNALMODULE_H

#include <Python.h>

#include "object.h"

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Example native gain processor; providers outlive their borrowed connections. */
typedef struct
{
    asig_object base; /**< Owned output, scheduling and arithmetic. */
    const asig_stream *input; /**< Borrowed audio input. */
    double db; /**< Scalar gain in decibels. */
    const asig_stream *db_stream; /**< Optional borrowed audio-rate gain. */
    asig_sample last_db; /**< Cached gain in decibels. */
    asig_sample gain_factor; /**< Cached linear multiplier. */
} asig_gain;

/**
 * @brief Initialize an inactive example processor with gain 0.5 dB and silent output.
 * @param self Uninitialized or destroyed stationary storage; failure is safe to destroy.
 * @param sample_rate Finite positive processing rate in Hz.
 * @param frames Positive fixed block length in samples.
 * @param allocator Copied callbacks or NULL; context outlives self.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT or ASIG_OUT_OF_MEMORY.
 */
asig_status asig_gain_init(asig_gain *self, double sample_rate, int frames, const asig_allocator *allocator);

/**
 * @brief Connect input without changing the gain cache or scheduling.
 * @param self Initialized processor; serialize all edits with rendering.
 * @param input Borrowed live source of at least base.bufsize samples.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves the old source.
 */
asig_status asig_gain_set_input(asig_gain *self, const asig_stream *input);

/**
 * @brief Change a scalar or audio-rate gain control without rendering.
 * @param self Initialized processor with serialized access.
 * @param db Scalar gain in decibels when source is NULL; processing clamps values below -120 dB.
 * @param source Optional borrowed source of at least base.bufsize samples; owner outlives connection.
 * @return ASIG_OK or ASIG_INVALID_ARGUMENT; failure preserves existing controls.
 */
asig_status asig_gain_set_db(asig_gain *self, double db, const asig_stream *source);

/**
 * @brief Render one block and apply common arithmetic without allocation.
 * @param self Initialized processor with live providers; unconnected input produces silence.
 */
void asig_gain_process(asig_gain *self);

/**
 * @brief Unregister and free output while leaving providers untouched.
 * @param self Initialized, zeroed or destroyed storage; NULL is accepted.
 */
void asig_gain_destroy(asig_gain *self);

/* Create one heap type per interpreter for the optional Python binding. */
PyTypeObject *PyoCreateGainType(PyObject *module);

/* Register the optional example type during extension initialization. */
#define EXTERNAL_OBJECTS \
    do \
    { \
        PyTypeObject *type = PyoCreateGainType(m); \
        if (!type) \
        { \
            return -1; \
        } \
        if (PyModule_AddObjectRef(m, "Gain_base", (PyObject *)type) < 0) \
        { \
            Py_DECREF(type); \
            return -1; \
        } \
        Py_DECREF(type); \
    } while (0);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // PYO_EXTERNALMODULE_H
