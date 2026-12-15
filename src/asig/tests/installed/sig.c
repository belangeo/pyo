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

#ifdef NDEBUG
#undef NDEBUG
#endif // NDEBUG

#include <asig.h>

#include <assert.h>

/* Observe completion without Python, and edit current-block arithmetic from the callback. */
static void completion(void *object)
{
    asig_var_port *self = (asig_var_port *)object;
    asig_object_set_add(&self->base,.25);
}

int main(void)
{
    asig_server server;
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,8000,7,2) == ASIG_OK);
    asig_sig value;
    asig_sig_to ramp;
    asig_var_port port;
    assert(asig_sig_init_from_server(&value,&server,NULL) == ASIG_OK);
    assert(asig_sig_to_init_from_server(&ramp,&server,0,NULL) == ASIG_OK);
    assert(asig_var_port_init_from_server(&port,&server,0,NULL) == ASIG_OK);
    assert(asig_sig_set_value(&value,.5,NULL) == ASIG_OK);
    assert(asig_sig_to_set_value(&ramp,0,&value.base.stream) == ASIG_OK);
    assert(asig_sig_to_set_time(&ramp,.001,NULL) == ASIG_OK);
    assert(asig_var_port_set_value(&port,.75) == ASIG_OK);
    assert(asig_var_port_set_time(&port,.001) == ASIG_OK);
    assert(asig_var_port_set_callback(&port,completion,&port) == ASIG_OK);
    asig_stream *streams[] = {&value.base.stream,&ramp.base.stream,&port.base.stream};
    for (int i = 0; i < 3; i++)
    {
        assert(asig_server_add(&server,streams[i]) == ASIG_OK);
        asig_stream_start(streams[i],0,0,0,0);
    }

    float output[14];
    for (int block = 0; block < 140; block++)
    {
        asig_server_process(&server,output,NULL,NULL);
    }

    assert(value.base.data[0] == .5);
    assert(ramp.current_value == .5 && ramp.base.data[0] == .5);
    assert(port.current_value == .75 && port.flag == 0 && port.base.data[0] == 1);
    asig_var_port_destroy(&port);
    asig_sig_to_destroy(&ramp);
    asig_sig_destroy(&value);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);

    return 0;
}
