#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
cd "$(dirname "$0")"
bundle() {
    node_modules/.bin/esbuild "$1" --bundle '--define:process.env.NODE_ENV="production"' \
        --platform=browser --target=es2020 --format=iife --minify --legal-comments=inline --outfile="$2"
}
bundle runner.js render.js
bundle live-entry.js live.js
