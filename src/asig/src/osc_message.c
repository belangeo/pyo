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

#include "osc_message.h"
#include "osc_network_internal.h"

asig_status asig_osc_message_init(asig_osc_message *self)
{
    if (!self)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    self->handle = lo_message_new();

    return self->handle ? ASIG_OK : ASIG_OUT_OF_MEMORY;
}

asig_status asig_osc_message_set(asig_osc_message *self, const asig_osc_value *values, size_t count)
{
    if (!self || !self->handle || (count && !values) || count > INT_MAX)
    {
        return ASIG_INVALID_ARGUMENT;
    }

    for (size_t i = 0; i < count; i++)
    {
        const asig_osc_value *value = &values[i];
        if ((int)value->type <= 0 || (int)value->type > UCHAR_MAX ||
            !strchr("ihfdsbmcTFN", (int)value->type) ||
            (value->type == ASIG_OSC_STRING && !value->value.string_value) ||
            (value->type == ASIG_OSC_BLOB && (value->value.blob.size > INT32_MAX ||
                (value->value.blob.size && !value->value.blob.data))) ||
            (value->type == ASIG_OSC_CHAR && value->value.character > 127))
        {
            return ASIG_INVALID_ARGUMENT;
        }
    }

    lo_message message = lo_message_new();
    if (!message)
    {
        return ASIG_OUT_OF_MEMORY;
    }

    for (size_t i = 0; i < count; i++)
    {
        const asig_osc_value *value = &values[i];
        int result = -1;
        switch (value->type)
        {
            case ASIG_OSC_INT32:
                result = lo_message_add_int32(message, value->value.int32_value);
                break;
            case ASIG_OSC_INT64:
                result = lo_message_add_int64(message, value->value.int64_value);
                break;
            case ASIG_OSC_FLOAT:
                result = lo_message_add_float(message, value->value.float_value);
                break;
            case ASIG_OSC_DOUBLE:
                result = lo_message_add_double(message, value->value.double_value);
                break;
            case ASIG_OSC_STRING:
                result = lo_message_add_string(message, value->value.string_value);
                break;
            case ASIG_OSC_CHAR:
                result = lo_message_add_char(message, (char)value->value.character);
                break;
            case ASIG_OSC_MIDI:
                result = lo_message_add_midi(message, (uint8_t *)value->value.midi);
                break;
            case ASIG_OSC_BLOB:
            {
                lo_blob blob = lo_blob_new((int32_t)value->value.blob.size, value->value.blob.data);
                if (blob)
                {
                    result = lo_message_add_blob(message, blob);
                    lo_blob_free(blob);
                }

                break;
            }

            case ASIG_OSC_TRUE:
                result = lo_message_add_true(message);
                break;
            case ASIG_OSC_FALSE:
                result = lo_message_add_false(message);
                break;
            case ASIG_OSC_NIL:
                result = lo_message_add_nil(message);
                break;
        }

        if (result < 0)
        {
            lo_message_free(message);

            return ASIG_OUT_OF_MEMORY;
        }
    }

    lo_message_free(self->handle);
    self->handle = message;

    return ASIG_OK;
}

const char *asig_osc_message_get_types(const asig_osc_message *self)
{
    return self && self->handle ? lo_message_get_types(self->handle) : NULL;
}

void asig_osc_message_destroy(asig_osc_message *self)
{
    if (self && self->handle)
    {
        lo_message_free(self->handle);
        self->handle = NULL;
    }
}
