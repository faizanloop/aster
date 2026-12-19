#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
base=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
exec python3 "$base/tools/run.py" "$@"
