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

/** @file osc.h
 * @brief Compatibility umbrella for the table oscillator and optional OSC networking component.
 */
#ifndef ASIG_OSC_H
#define ASIG_OSC_H

#include "asig_config.h"
#include "table_osc.h"

#if ASIG_HAS_OSC

#include "osc_receiver.h"
#include "osc_receive.h"
#include "osc_send.h"
#include "osc_list_receiver.h"
#include "osc_list_receive.h"
#include "osc_message.h"
#include "osc_data_send.h"
#include "osc_data_receive.h"
#include "osc_value.h"

#endif // ASIG_HAS_OSC

#endif // ASIG_OSC_H
