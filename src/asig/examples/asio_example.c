/* SPDX-License-Identifier: ISC
 * Copyright (c) 2026 Olivier Belanger
 * Permission to use, copy, modify, and/or distribute this software for any purpose with or without fee is
 * hereby granted, provided that the above copyright notice and this permission notice appear in all copies.
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE
 * INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE
 * FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS
 * OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING
 * OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include "asio_backend.h"

#include <stdio.h>
#include <string.h>

static int print_driver(void *context, const char *id, const char *name)
{
    (void)context;
    printf("%s  %s\n", id, name);

    return 1;
}

int main(int argc, char **argv)
{
    asig_asio backend = {0};
    if (argc > 1 && strcmp(argv[1], "--validation") == 0)
    {
        return asig_asio_close(&backend) == ASIG_OK && !asig_asio_is_usable(&backend) ? 0 : 1;
    }

    return asig_asio_enumerate(print_driver, NULL) == ASIG_OK ? 0 : 1;
}
