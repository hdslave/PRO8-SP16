#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

if [ "$#" -ne 2 ]; then
    printf 'Usage: %s path/to/PRO8.clap path/to/package.zip\n' "$0" >&2
    exit 2
fi

script_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
binary=$1
output_dir=$(CDPATH='' cd -- "$(dirname -- "$2")" && pwd)
output=$output_dir/$(basename -- "$2")
if [ -e "$output" ]; then
    printf 'Output already exists: %s\n' "$output" >&2
    exit 1
fi

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/Plugins" "$stage/PluginDocs/PRO8-docs"
cp "$binary" "$stage/Plugins/PRO8.clap"
cp "$script_dir/README.md" "$script_dir/../LICENSE" "$script_dir/LICENSE.sp16plugins" \
    "$script_dir/CLAP-MIT.txt" "$script_dir/LICENSE.screen" "$script_dir/LICENSE.BarlowCondensed" \
    "$script_dir/../core/fonts/DSEG-LICENSE.txt" "$stage/PluginDocs/PRO8-docs/"
(
    cd "$stage"
    zip -q -r "$output" Plugins PluginDocs
)
