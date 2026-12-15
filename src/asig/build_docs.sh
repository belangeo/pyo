#!/bin/sh
# SPDX-License-Identifier: ISC
#
# Copyright (c) 2026 Olivier Belanger
#
# Permission to use, copy, modify, and/or distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

set -eu

# Check the documentation generator before creating any output.
if ! command -v doxygen >/dev/null 2>&1
then
    printf '%s\n' 'Error: Doxygen is required. Install it and make sure doxygen is on PATH.' >&2
    exit 1
fi

# Resolve source and output paths relative to this script, regardless of caller location.
asig_directory=$(CDPATH= cd -P -- "$(dirname -- "$0")" && pwd)
cd "$asig_directory"

# Build the public HTML reference using the versioned configuration.
doxygen Doxyfile

printf '\nDocumentation: %s/build-docs/html/index.html\n' "$asig_directory"
