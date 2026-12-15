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

#include "asig.h"
#include "osc.h"

#include <stdio.h>

int main(void)
{
    asig_server server = {0};
    asig_osc_receiver receiver = {0};
    asig_osc_receive control = {0};
    int result = 1;
    if (asig_server_init(&server, NULL) != ASIG_OK ||
        asig_server_configure(&server, 48000, 64, 1) != ASIG_OK ||
        asig_osc_receiver_init_from_server(&receiver, &server, 0, NULL) != ASIG_OK ||
        asig_osc_receiver_add_address(&receiver, "/control") != ASIG_OK ||
        asig_osc_receive_init_from_server(&control, &server, &receiver, "/control", NULL) != ASIG_OK ||
        asig_server_add(&server, &receiver.stream) != ASIG_OK ||
        asig_server_add(&server, &control.base.stream) != ASIG_OK)
    {
        goto cleanup;
    }

    asig_osc_receiver_set_value(&receiver, "/control", 1);
    asig_stream_start(&receiver.stream, 0, 0, 0, 0);
    asig_object_play(&control.base);
    float output[64];
    for (int block = 0; block < 32; block++)
    {
        asig_server_process(&server, output, NULL, NULL);
    }

    if (control.base.data[63] > .9 && control.base.data[63] < 1)
    {
        printf(
            "OSC port %d, smoothed control %.8f\n",
            asig_osc_receiver_get_port(&receiver),
            (double)control.base.data[63]
        );
        result = 0;
    }

cleanup:
    asig_osc_receive_destroy(&control);
    asig_osc_receiver_destroy(&receiver);
    asig_server_destroy(&server);

    return result;
}
