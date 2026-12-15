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

int main(void)
{
    asig_server server;
    asig_sample values[] = {0,0,1,1,0,1,0};
    asig_stream source;
    asig_stream_init(&source,7,values,NULL,NULL);
    assert(asig_server_init(&server,NULL) == ASIG_OK);
    assert(asig_server_configure(&server,8000,7,2) == ASIG_OK);
    asig_select select;
    asig_change change;
    assert(asig_select_init_from_server(&select,&server,&source,1,NULL) == ASIG_OK);
    assert(asig_change_init_from_server(&change,&server,&source,NULL) == ASIG_OK);
    assert(asig_server_add(&server,&select.base.stream) == ASIG_OK);
    assert(asig_server_add(&server,&change.base.stream) == ASIG_OK);
    asig_stream_start(&select.base.stream,0,0,0,0);
    asig_stream_start(&change.base.stream,0,0,0,0);
    float output[14];
    asig_server_process(&server,output,NULL,NULL);
    assert(select.base.data[0] == 0 && select.base.data[2] == 1 && select.base.data[3] == 0);
    assert(change.base.data[0] == 0 && change.base.data[2] == 1 && change.base.data[4] == 1);
    assert(select.last_value == 0 && change.last_value == 0);
    assert(asig_select_set_value(&select,0) == ASIG_OK);
    asig_stream_stop(&select.base.stream);
    asig_stream_start(&select.base.stream,0,0,0,0);
    asig_server_process(&server,output,NULL,NULL);
    assert(select.base.data[0] == 0 && select.base.data[4] == 1);
    asig_select_destroy(&select);
    asig_change_destroy(&change);
    assert(server.stream_count == 0);
    asig_server_destroy(&server);

    return 0;
}
