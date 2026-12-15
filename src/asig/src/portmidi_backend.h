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

/**
 * @file portmidi_backend.h
 * @brief Optional PortMidi discovery, timestamped MIDI I/O, and independent polling.
 */
#ifndef ASIG_PORTMIDI_BACKEND_H
#define ASIG_PORTMIDI_BACKEND_H

#include "types.h"

#include <portmidi.h>

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Maximum number of input or output devices owned by a backend. */
#define ASIG_PORTMIDI_DEVICE_CAPACITY 64

/** @brief Private device handles, polling thread, and synchronization state. */
typedef struct asig_portmidi_state asig_portmidi_state;

/** @brief A packed short/SysEx-word MIDI message with its PortTime millisecond timestamp and input device ID. */
typedef struct
{
    int32_t message; /**< Packed PortMidi message; low byte is status, following bytes are data. */
    int32_t timestamp; /**< PortTime milliseconds, using the library's signed 32-bit wrapping clock. */
    int device; /**< Source PortMidi device index. */
} asig_midi_event;

/**
 * @brief Optional independent polling callback, invoked on the backend's polling thread.
 * @param context Borrowed host state, kept alive until polling stops and close completes.
 * @param event Borrowed event valid only during the call.
 * @note Do not close/destroy host state inside this callback. Stop polling may be requested here;
 *     final joining and resource destruction must run on the control thread.
 */
typedef void (*asig_portmidi_receive_fn)(void *context, const asig_midi_event *event);

/**
 * @brief Selects MIDI input and output devices and polling options.
 *
 * Device selection copied/consumed during open; zero counts disable the corresponding direction.
 *
 * Each ID selects a device. A single -1 selects the system default; a single ID greater than or equal
 * to the device count selects all matching devices. Multiple IDs select only those devices, without
 * duplicates. Unavailable/incorrect-direction devices are skipped. At most 64 devices per direction
 * are opened. Strings and device descriptors remain owned by PortMidi while any lease remains held.
 */
typedef struct
{
    const int *input_devices; /**< Borrowed input ID array, read only during open. */
    size_t input_count; /**< Number of input ID selections. */
    const int *output_devices; /**< Borrowed output ID array, read only during open. */
    size_t output_count; /**< Number of output ID selections. */
    int allow_ms_mapper; /**< Nonzero to allow Microsoft MIDI Mapper/GS Wavetable Synth outputs. */
    int32_t input_filter; /**< PortMidi PM_FILT_* flags; zero disables filtering. */
    asig_portmidi_receive_fn receive; /**< Optional independent polling callback, started explicitly. */
    void *context; /**< Borrowed callback state, alive until close. */
} asig_portmidi_config;

/**
 * @brief Receives and sends MIDI events through PortMidi devices.
 *
 * Zero initialize; do not copy or move an open backend. Control operations must be serialized. Stream
 * access is synchronized; writes may run alongside polling. Close before destroying callback state.
 * Separate instances, device queries, listeners, dispatchers, and servers share initialization leases.
 *
 * Device owner with a shared library/timer lease and optional independent polling thread.
 */
typedef struct
{
    asig_portmidi_state *state; /**< Private owned state; hosts must not modify it. */
} asig_portmidi;

/**
 * @brief Acquire a shared PortMidi/PortTime lease for discovery or external native use.
 * @return ASIG_OK, ASIG_IO_ERROR if library/timer initialization fails, or ASIG_OUT_OF_MEMORY
 *     if the shared lease counter is exhausted.
 * @note Pair each success with release. Query descriptor pointers remain valid until that lease is released.
 */
asig_status asig_portmidi_acquire(void);
/**
 * @brief Release one shared lease, stopping only resources initialized by the final owner.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT when no lease exists, or ASIG_IO_ERROR on termination failure.
 */
asig_status asig_portmidi_release(void);
/** @brief Count devices under an acquired lease. @return Device count, or a negative library error. */
int asig_portmidi_device_count(void);
/** @brief Get default input under a lease. @return Device index, or pmNoDevice when unavailable. */
int asig_portmidi_default_input(void);
/** @brief Get default output under a lease. @return Device index, or pmNoDevice when unavailable. */
int asig_portmidi_default_output(void);
/**
 * @brief Inspect a device under an acquired lease.
 * @param device Device index.
 * @return Borrowed PortMidi descriptor, valid until release, or NULL for an invalid device.
 */
const PmDeviceInfo *asig_portmidi_device_info(int device);
/**
 * @brief Describe a PortMidi error without initialization.
 * @param error PortMidi error code.
 * @return Borrowed static error text.
 */
const char *asig_portmidi_error_text(PmError error);
/** @brief Read the shared PortTime clock. @return Wrapping milliseconds, or zero when the timer is stopped. */
int32_t asig_portmidi_time(void);
/**
 * @brief Open selected inputs/outputs and acquire a library/timer lease.
 *
 * Individual unavailable ports are skipped; success requires at least one opened port. All failed/partial
 * opens clean up handles and leases, leaving self safe to close/retry. Output latency is one millisecond.
 * @param self Zero-initialized or closed backend.
 * @param config Selection arrays borrowed only for this call; callback/context are copied.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY, or ASIG_IO_ERROR on library, timer,
 *     synchronization, or device failure, including when no selected ports can be opened.
 */
asig_status asig_portmidi_open(asig_portmidi *self, const asig_portmidi_config *config);
/**
 * @brief Count opened input/output handles without querying the library.
 * @param self Backend, or NULL.
 * @param output Nonzero selects outputs; zero selects inputs.
 * @return Open handle count, or zero when closed.
 */
size_t asig_portmidi_count(const asig_portmidi *self, int output);
/**
 * @brief Obtain an opened device ID by position.
 * @param self Open backend.
 * @param output Nonzero selects outputs; zero selects inputs.
 * @param index Zero-based opened-handle position.
 * @return PortMidi device ID, or -1 for invalid/closed arguments.
 */
int asig_portmidi_device(const asig_portmidi *self, int output, size_t index);
/**
 * @brief Read a bounded set of queued input events in device order, without waiting or allocating.
 * @param self Open backend; manual reads cannot run while independent polling is active.
 * @param events Writable array of capacity events; NULL is permitted only when capacity is zero.
 * @param capacity Maximum number of events to consume.
 * @param count Writable number of copied events, set to zero before reading.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_IO_ERROR on a device read error; partial events are retained.
 */
asig_status asig_portmidi_read(asig_portmidi *self, asig_midi_event *events, size_t capacity, size_t *count);
/**
 * @brief Write a packed short message with a delay relative to the shared millisecond clock.
 * @param self Open backend.
 * @param device Output device ID, or -1 to broadcast to opened outputs.
 * @param message Packed PortMidi status/data bytes.
 * @param delay_ms Signed millisecond delay; negative delays request a past timestamp.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for missing output/unknown device, or ASIG_IO_ERROR on write failure.
 */
asig_status asig_portmidi_send(asig_portmidi *self, int device, int32_t message, int32_t delay_ms);
/**
 * @brief Schedule a note-on and velocity-zero note-off using one common clock snapshot.
 * @param self Open backend; sends to every opened output.
 * @param pitch MIDI note number, 0 through 127.
 * @param velocity MIDI note-on velocity, 0 through 127.
 * @param channel MIDI channel, 1 through 16; zero is treated as channel 1.
 * @param duration_ms Nonnegative note duration in milliseconds.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_IO_ERROR if any selected device write fails.
 */
asig_status asig_portmidi_note(asig_portmidi *self, int pitch, int velocity, int channel, int32_t duration_ms);
/**
 * @brief Write a complete SysEx message with bounded termination validation.
 * @param self Open backend.
 * @param device Output device ID, or -1 to broadcast.
 * @param message Borrowed bytes beginning with F0 and ending with F7; not retained after return.
 * @param size Number of valid message bytes, at least two.
 * @param delay_ms Signed delay in milliseconds relative to PortTime.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid/unterminated messages or targets, or ASIG_IO_ERROR.
 */
asig_status asig_portmidi_send_sysex(
    asig_portmidi *self,
    int device,
    const unsigned char *message,
    size_t size,
    int32_t delay_ms
);
/**
 * @brief Start independent polling at approximately one-millisecond intervals.
 * @param self Open backend with input devices and a receive callback; control-thread operation.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_IO_ERROR if the worker cannot start.
 */
asig_status asig_portmidi_start_polling(asig_portmidi *self);
/**
 * @brief Stop/join polling; a callback-thread call only requests stopping and must be joined later.
 * @param self Backend, or NULL; closed/inactive/repeated calls are accepted.
 */
void asig_portmidi_stop_polling(asig_portmidi *self);
/**
 * @brief Check whether the caller is this backend's polling thread.
 * @param self Backend, or NULL.
 * @return Nonzero inside its worker; zero otherwise. Do not race close or worker creation.
 */
int asig_portmidi_is_poll_thread(const asig_portmidi *self);
/**
 * @brief Stop polling, close every handle, and release the backend's shared lease.
 * @note Queued output follows the host driver's normal close/flush behavior.
 * @param self Backend, or NULL; closed/zero state and repeated calls are accepted.
 * @return ASIG_OK, ASIG_IO_ERROR after cleanup failure, or ASIG_INVALID_ARGUMENT from a polling callback.
 */
asig_status asig_portmidi_close(asig_portmidi *self);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_PORTMIDI_BACKEND_H
