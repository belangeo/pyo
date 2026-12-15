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

#include "midi_note.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* Preserve the original sample-precision power conversion. */
#ifdef ASIG_USE_DOUBLE
#define MIDI_POW pow
#else
#define MIDI_POW powf
#endif // ASIG_USE_DOUBLE

static int midi_note_pitch_is_in(int *buf, int pitch, int len)
{
    int i;
    int isIn = 0;

    for (i = 0; i < len; i++)
    {
        if (buf[i * 3] == pitch)
        {
            isIn = 1;
            break;
        }
    }

    return isIn;
}

static int midi_note_next_empty_voice(int *buf, int voice, int len)
{
    int i, tmp;
    int next = -1;

    for (i = 1; i <= len; i++)
    {
        tmp = (i + voice) % len;

        if (buf[tmp * 3 + 1] == 0)
        {
            next = tmp;
            break;
        }
    }

    return next;
}

static int midi_note_which_voice(int *buf, int pitch, int len)
{
    int i;
    int voice = 0;

    for (i = 0; i < len; i++)
    {
        if (buf[i * 3] == pitch)
        {
            voice = i;
            break;
        }
    }

    return voice;
}

void asig_midi_note_all_notes_off(asig_midi_note *self, int current_pitch)
{
    int i, pitch, samp;
    const asig_midi_message *buf = self->midi_input->events;

    for (i = 0; i < self->voices; i++)
    {
        pitch = self->note_buf[i * 3];
        if (pitch != -1 && (pitch != current_pitch || current_pitch == -1))
        {
            samp = asig_midi_input_position(
                self->midi_input,
                (size_t)i < self->midi_input->capacity ? buf[i].timestamp : 0,
                self->base.sr,
                self->base.bufsize
            );
            self->note_buf[i * 3] = -1;
            self->note_buf[i * 3 + 1] = 0;
            self->note_buf[i * 3 + 2] = samp;
            self->trigger_streams[self->base.bufsize * (i * 2 + 1) + samp] = 1.0;
        }
    }

}

static void midi_note_grab(asig_midi_note *self, const asig_midi_message *buffer, int count)
{
    int i, ok, voice, kind, samp, pitchIsInBuffer = 0;

    for (i = 0; i < count; i++)
    {
        int status = asig_midi_status(buffer[i].message);    // Temp note event holders
        int pitch = asig_midi_data1(buffer[i].message);
        int velocity = asig_midi_data2(buffer[i].message);

        if (self->channel == 0)
        {
            if (((status & 0xF0) == 0x90 || (status & 0xF0) == 0x80) &&
                pitch >= self->first && pitch <= self->last &&
                (velocity == 0 || (velocity >= self->first_velocity && velocity <= self->last_velocity)))
            {
                ok = 1;
            }
            else
            {
                ok = 0;
            }
        }
        else
        {
            if ((status == (0x90 | (self->channel - 1)) || status == (0x80 | (self->channel - 1))) &&
                pitch >= self->first && pitch <= self->last &&
                (velocity == 0 || (velocity >= self->first_velocity && velocity <= self->last_velocity)))
            {
                ok = 1;
            }
            else
            {
                ok = 0;
            }
        }

        if (ok == 1)
        {
            samp = asig_midi_input_position(self->midi_input, buffer[i].timestamp, self->base.sr, self->base.bufsize);

            if ((status & 0xF0) == 0x80)
            {
                kind = 0;
            }

            else if ((status & 0xF0) == 0x90 && velocity == 0)
            {
                kind = 0;
            }

            else
            {
                kind = 1;
                if (self->hold_mode > 2)
                {
                    asig_midi_note_all_notes_off((asig_midi_note *)self, pitch);
                }

            }

            pitchIsInBuffer = midi_note_pitch_is_in(self->note_buf, pitch, self->voices);

            if (pitchIsInBuffer == 0 && kind == 1)
            {

                if (self->hold_mode == 2 || self->hold_mode == 4)
                {
                    velocity = 127;
                }

                //PySys_WriteStdout("%i, %i, %i\n", status, pitch, velocity);
                if (!self->stealing)
                {
                    voice = midi_note_next_empty_voice(self->note_buf, self->voice_count, self->voices);

                    if (voice != -1)
                    {
                        self->voice_count = voice;
                        self->note_buf[voice * 3] = pitch;
                        self->note_buf[voice * 3 + 1] = velocity;
                        self->note_buf[voice * 3 + 2] = samp;
                        self->trigger_streams[self->base.bufsize * (self->voice_count * 2) + samp] = 1.0;
                    }
                }
                else
                {
                    self->voice_count = (self->voice_count + 1) % self->voices;
                    self->note_buf[self->voice_count * 3] = pitch;
                    self->note_buf[self->voice_count * 3 + 1] = velocity;
                    self->note_buf[self->voice_count * 3 + 2] = samp;
                    self->trigger_streams[self->base.bufsize * (self->voice_count * 2) + samp] = 1.0;
                }
            }
            else if (pitchIsInBuffer == 1 && ((kind == 0 && self->hold_mode == 0) || (kind == 1 && self->hold_mode > 0)))
            {
                //PySys_WriteStdout("%i, %i, %i\n", status, pitch, velocity);
                voice = midi_note_which_voice(self->note_buf, pitch, self->voices);
                self->note_buf[voice * 3] = -1;
                self->note_buf[voice * 3 + 1] = 0;
                self->note_buf[voice * 3 + 2] = samp;
                self->trigger_streams[self->base.bufsize * (voice * 2 + 1) + samp] = 1.0;
            }
        }
    }
}

void asig_midi_note_process(asig_midi_note *self)
{
    const asig_midi_message *tmp;
    int i, count;

    for (i = 0; i < self->base.bufsize * self->voices * 2; i++)
    {
        self->trigger_streams[i] = 0.0;
    }

    if (self->event_count > 0)
    {
        midi_note_grab((asig_midi_note *)self, self->midi_events, self->event_count);
    }

    self->event_count = 0;

    tmp = self->midi_input->events;
    count = (int)self->midi_input->count;

    if (count > 0)
    {
        midi_note_grab((asig_midi_note *)self, tmp, count);
    }

}

asig_sample asig_midi_note_get_value(const asig_midi_note *self, int voice, int which, int *position)
{
    if (!self || !self->note_buf || voice < 0 || voice >= self->voices || which < 0 || which > 1)
    {
        if (position)
        {
            *position = 0;
        }

        return -1;
    }

    asig_sample val = -1.0;
    int midival = self->note_buf[voice * 3 + which];

    if (which == 0 && midival != -1)
    {
        if (self->scale == 0)
        {
            val = midival;
        }

        else if (self->scale == 1)
        {
            val = 8.1757989156437 * MIDI_POW(1.0594630943593, midival);
        }

        else if (self->scale == 2)
        {
            val = MIDI_POW(1.0594630943593, midival - self->central_key);
        }

    }
    else if (which == 0)
    {
        val = (asig_sample)midival;
    }

    else if (which == 1)
    {
        val = (asig_sample)midival / 127.;
    }

    if (position)
    {
        *position = self->note_buf[voice * 3 + 2];
    }

    return val;
}

asig_status asig_midi_note_add_event(asig_midi_note *self, int pitch, int velocity)
{
    if (!self || !self->note_buf || pitch < 0 || pitch > 127 || velocity < 0 || velocity > 127)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    int status = self->channel == 0 ? 0x90 : 0x90 | (self->channel - 1);
    self->midi_events[self->event_count].message = asig_midi_pack(status, pitch, velocity);
    self->midi_events[self->event_count++].timestamp = 0;
    if (self->event_count == 64)
    {
        self->event_count = 0;
    }

    return ASIG_OK;
}

const asig_stream * asig_midi_note_get_trigger(const asig_midi_note *self, int voice, int mode)
{
    if (!self || voice < 0 || voice >= self->voices || mode < 0 || mode > 1)
    {
        return NULL;
    }

    return asig_multi_output_get_output(&self->base, (size_t)voice * 2 + mode);
}

asig_status asig_midi_note_set_scale(asig_midi_note *self, int value)
{
    if (!self || !self->base.samples || !(value >= 0 && value <= 2))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->scale = value;

    return ASIG_OK;
}

asig_status asig_midi_note_set_first(asig_midi_note *self, int value)
{
    if (!self || !self->base.samples || !(value >= 0 && value <= 127))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->first = value;

    return ASIG_OK;
}

asig_status asig_midi_note_set_last(asig_midi_note *self, int value)
{
    if (!self || !self->base.samples || !(value >= 0 && value <= 127))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->last = value;

    return ASIG_OK;
}

asig_status asig_midi_note_set_channel(asig_midi_note *self, int value)
{
    if (!self || !self->base.samples || !(value >= 0 && value <= 16))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->channel = value;

    return ASIG_OK;
}

asig_status asig_midi_note_set_central_key(asig_midi_note *self, int value)
{
    if (!self || !self->base.samples || !(value >= self->first && value <= self->last))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->central_key = value;

    return ASIG_OK;
}

asig_status asig_midi_note_set_stealing(asig_midi_note *self, int value)
{
    if (!self || !self->base.samples || !(1))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->stealing = value;

    return ASIG_OK;
}

asig_status asig_midi_note_set_holdmode(asig_midi_note *self, int value)
{
    if (!self || !self->base.samples || !(value >= 0 && value <= 4))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->hold_mode = value;

    return ASIG_OK;
}

asig_status asig_midi_note_set_first_velocity(asig_midi_note *self, int value)
{
    if (!self || !self->base.samples || !(value >= 1 && value <= 127))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->first_velocity = value;
    if (self->first_velocity > self->last_velocity)
    {
        int previous = self->first_velocity;
        self->first_velocity = self->last_velocity;
        self->last_velocity = previous;
    }

    return ASIG_OK;
}

asig_status asig_midi_note_set_last_velocity(asig_midi_note *self, int value)
{
    if (!self || !self->base.samples || !(value >= 1 && value <= 127))
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->last_velocity = value;
    if (self->first_velocity > self->last_velocity)
    {
        int previous = self->first_velocity;
        self->first_velocity = self->last_velocity;
        self->last_velocity = previous;
    }

    return ASIG_OK;
}

static void process_callback(void *object)
{
    asig_midi_note_process(object);
}

void asig_midi_note_destroy(asig_midi_note *self)
{
    if (!self)
    {
        return;
    }

    if (self->note_buf)
    {
        self->base.allocator.free(self->base.allocator.context, self->note_buf);
    }

    asig_multi_output_destroy(&self->base);
    memset(self, 0, sizeof(*self));
}

asig_status asig_midi_note_init(
    asig_midi_note *self,
    double sample_rate,
    int frames,
    const asig_midi_input *midi_input,
    int voices,
    int scale,
    int first,
    int last,
    int channel,
    const asig_allocator *allocator
)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_allocator selected = allocator ? *allocator : asig_default_allocator();
    memset(self, 0, sizeof(*self));
    if (!asig_midi_input_is_valid(midi_input) ||
        channel < 0 ||
        channel > 16 ||
        frames <= 0 ||
        frames > INT_MAX / 2 ||
        voices <= 0 ||
        voices > INT_MAX / (2 * frames) ||
        voices > INT_MAX / 3 ||
        (size_t)voices > SIZE_MAX / (3 * sizeof(int)) ||
        !asig_multi_output_size_is_valid(frames, (size_t)voices * 2) ||
        scale < 0 ||
        scale > 2 ||
        first < 0 ||
        first > 127 ||
        last < 0 ||
        last > 127)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    asig_status status = asig_multi_output_init(
        &self->base,
        sample_rate,
        frames,
        (size_t)voices * 2,
        &selected,
        process_callback,
        self
    );
    if (status != ASIG_OK)
    {
        return status;
    }

    self->midi_input = midi_input;
    self->voices = voices;
    self->scale = scale;
    self->first = first;
    self->last = last;
    self->channel = channel;
    self->central_key = (first + last) / 2;
    self->first_velocity = 1;
    self->last_velocity = 127;
    self->trigger_streams = self->base.samples;
    self->note_buf = selected.alloc(selected.context, (size_t)voices * 3 * sizeof(int));
    if (!self->note_buf)
    {
        asig_midi_note_destroy(self);

        return ASIG_OUT_OF_MEMORY;
    }

    for (int voice = 0; voice < voices; voice++)
    {
        self->note_buf[voice * 3] = -1;
        self->note_buf[voice * 3 + 1] = self->note_buf[voice * 3 + 2] = 0;
    }

    return ASIG_OK;
}

asig_status asig_midi_note_init_from_server(
    asig_midi_note *self,
    const asig_server *server,
    const asig_midi_input *midi_input,
    int voices,
    int scale,
    int first,
    int last,
    int channel,
    const asig_allocator *allocator
)
{
    return asig_midi_note_init(
        self,
        server ? asig_server_get_sample_rate(server) : 0,
        server ? asig_server_get_buffer_size(server) : 0,
        midi_input,
        voices,
        scale,
        first,
        last,
        channel,
        allocator
    );
}
