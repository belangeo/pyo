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
 * @file jack_backend.h
 * @brief Optional standalone JACK audio and short-message MIDI driver.
 */

#ifndef ASIG_JACK_BACKEND_H
#define ASIG_JACK_BACKEND_H

#include "server.h"

#include <jack/jack.h>
#include <jack/midiport.h>

#ifdef __cplusplus
extern "C"
{
#endif // __cplusplus

/** @brief Private driver storage; owned exclusively by an asig_jack instance. */
typedef struct asig_jack_state asig_jack_state;

/**
 * @brief Host callbacks, invoked on JACK threads without a language runtime lock.
 *
 * All fields are optional. Processing/transport callbacks must be real-time safe.
 * Callbacks must not close/deactivate the driver or reconfigure/destroy the renderer.
 * Keep context alive through close.
 */
typedef struct
{
    /** @brief Borrowed state supplied unchanged to every callback. */
    void *context;
    /**
     * @brief Decide whether this block should render; absent means render.
     * @param context Borrowed host state.
     * @return Nonzero to render; zero to silence audio and discard incoming MIDI for this block.
     */
    int (*enabled)(void *context);
    /**
     * @brief Render a block, overriding the default asig_server_process call.
     * @param context Borrowed host state.
     * @param input Borrowed interleaved input, or NULL without capture; valid only during this call.
     * @param output Writable interleaved float output; fill every sample in the negotiated block.
     */
    void (*render)(void *context, const asig_sample *input, float *output);
    /**
     * @brief Receive a short MIDI message before rendering; long messages are skipped.
     * @param context Borrowed host state.
     * @param frame Zero-based sample offset within the current block.
     * @param data Borrowed message bytes, valid only during this call.
     * @param size Message byte count, from one through three.
     */
    void (*midi)(void *context, uint32_t frame, const unsigned char *data, size_t size);
    /**
     * @brief Observe JACK transport each process cycle, before the enabled hook; absent ignores transport.
     * @param context Borrowed host state.
     * @param state Current JACK transport state.
     */
    void (*transport)(void *context, jack_transport_state_t state);
    /**
     * @brief Notify that JACK shut down or changed dimensions; close/reopen later on the control thread.
     * @param context Borrowed host state.
     * @note Called on a JACK notification thread. Must not close/deactivate the driver here.
     */
    void (*unavailable)(void *context);
} asig_jack_hooks;

/**
 * @brief Selects JACK audio, MIDI and connection settings.
 *
 * Input and output offsets register additional leading ports, excluded from the interleaved buffers.
 * Output channel count comes from server->nchnls, set by asig_server_configure before open.
 *
 * Configuration copied by open; zero initialization selects playback without MIDI.
 */
typedef struct
{
    const char *client_name; /**< Nonempty client name, borrowed only during open. */
    const char *server_name; /**< JACK server name, or NULL for the default; borrowed only during open. */
    int input_channels; /**< Number of capture channels, zero to disable capture. */
    int input_offset; /**< Nonnegative number of unused leading capture ports. */
    int output_offset; /**< Nonnegative number of unused leading playback ports. */
    int midi; /**< Nonzero to register one MIDI input and one MIDI output. */
    int no_start_server; /**< Nonzero to fail instead of starting a missing JACK server. */
    asig_jack_hooks hooks; /**< Copied callbacks; callback state remains borrowed. */
} asig_jack_config;

/**
 * @brief Exchanges audio and MIDI with a JACK server.
 *
 * Zero initialize before first open. Do not copy or move an open driver. The renderer and its streams
 * remain borrowed and must outlive close. Members are read-only to hosts; JACK handles allow explicit
 * connections and renaming through libjack. Serialize control operations and renderer edits with audio
 * processing (normally deactivate first). Open/close/activate/deactivate are control-thread operations.
 *
 * JACK driver owning its client, ports, buffers, and bounded MIDI queue.
 */
typedef struct
{
    jack_client_t *client; /**< Owned client; NULL when closed. */
    jack_port_t **input_ports; /**< Owned array of input_channels + input_offset handles plus NULL sentinel. */
    jack_port_t **output_ports; /**< Owned array of server channels + output_offset handles plus NULL sentinel. */
    jack_port_t *midi_input_port; /**< Optional owned MIDI capture port. */
    jack_port_t *midi_output_port; /**< Optional owned MIDI playback port. */
    asig_jack_state *state; /**< Private owned processing state. */
} asig_jack;

/**
 * @brief Open an inactive JACK client, negotiate dimensions, and allocate all processing storage.
 *
 * The initialized server must have a configured positive output channel count and an empty stream registry.
 * On success its sample rate and block size match JACK. Initialize processors afterward. Failure closes
 * partial resources and leaves self safe to close/retry. Server configuration can change on allocation failure.
 * No Python or pyo runtime is involved. Queue capacity is bounded at 512 pending plus 512 incoming messages.
 * @param self Zero-initialized or closed driver storage.
 * @param server Borrowed initialized/configured renderer with an empty registry.
 * @param config Configuration borrowed during this call; hooks and scalar settings are copied.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, ASIG_OUT_OF_MEMORY, or ASIG_IO_ERROR on JACK failure.
 */
asig_status asig_jack_open(asig_jack *self, asig_server *server, const asig_jack_config *config);

/**
 * @brief Activate callbacks after processors and host state have been initialized.
 * @param self Open driver; repeated activation succeeds without doing anything.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT when closed, or ASIG_IO_ERROR after JACK failure/shutdown.
 */
asig_status asig_jack_activate(asig_jack *self);

/**
 * @brief Stop callbacks and wait for in-flight processing before editing or destroying host state.
 * @param self Open driver, or zero/closed storage; repeated deactivation is safe.
 * @return ASIG_OK, or ASIG_IO_ERROR if JACK deactivation fails.
 */
asig_status asig_jack_deactivate(asig_jack *self);

/**
 * @brief Deactivate, close the client, and release driver storage without destroying the renderer.
 * @param self Driver storage; NULL, zero state, and repeated calls are accepted.
 * @return ASIG_OK, or ASIG_IO_ERROR if JACK cleanup reports failure; local storage is always released.
 */
asig_status asig_jack_close(asig_jack *self);

/**
 * @brief Check whether shutdown or a live configuration change requires closing and reopening the driver.
 *
 * A changed block size/sample rate silences output instead of resizing live processors. JACK shutdown
 * similarly prevents rendering. Poll on the control thread and close before destroying any host state.
 * @param self Driver storage, or NULL.
 * @return Nonzero when an open driver remains usable; zero when closed, shut down, or configuration changed.
 */
int asig_jack_is_usable(const asig_jack *self);

/**
 * @brief Enqueue a short MIDI message without allocation or blocking.
 *
 * Serialize producers; one producer may run concurrently with the JACK consumer. Do not race close.
 * Messages are sent before rendering the block containing their absolute frame; late messages use frame zero.
 * Equal-time messages retain enqueue order. Messages remain queued while the host enabled hook is false.
 * Due messages exceeding JACK's per-cycle MIDI buffer capacity are dropped.
 * @param self Open driver with MIDI enabled.
 * @param frame Absolute renderer sample time, measured from server->elapsed_samples origin.
 * @param data One through three MIDI bytes, copied before return.
 * @param size Number of bytes to copy, from one through three.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT for invalid input/state, or ASIG_OUT_OF_MEMORY when the queue is full.
 */
asig_status asig_jack_send_midi(asig_jack *self, uint64_t frame, const unsigned char *data, size_t size);

/**
 * @brief Connect an owned local port to an existing external port in the appropriate direction.
 * @param self Open driver; activation is recommended before connecting.
 * @param port Borrowed local audio or MIDI port belonging to self.
 * @param external Full external JACK port name, borrowed during the call.
 * @return ASIG_OK including existing connections, ASIG_INVALID_ARGUMENT, or ASIG_IO_ERROR on connection failure.
 */
asig_status asig_jack_connect(asig_jack *self, jack_port_t *port, const char *external);

/**
 * @brief Rename an owned local port without changing existing connections.
 * @param self Open driver.
 * @param port Borrowed local audio or MIDI port belonging to self.
 * @param name Nonempty short name, borrowed during the call.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_IO_ERROR when JACK rejects the name.
 */
asig_status asig_jack_rename(asig_jack *self, jack_port_t *port, const char *name);

/**
 * @brief Connect audio ports in order to the available system capture/playback ports.
 *
 * Missing system ports report failure; existing successful connections are retained. Leading offset ports
 * are included, matching the registered JACK channel numbering. Extra local or system ports remain unconnected.
 * @param self Open, activated driver.
 * @param capture Nonzero to connect available system outputs to capture ports.
 * @param playback Nonzero to connect playback ports to available system inputs.
 * @return ASIG_OK, ASIG_INVALID_ARGUMENT, or ASIG_IO_ERROR for missing ports or connection failure.
 */
asig_status asig_jack_autoconnect(asig_jack *self, int capture, int playback);

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // ASIG_JACK_BACKEND_H
