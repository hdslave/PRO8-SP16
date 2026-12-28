#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The SP-16 release ZIP, whose contents are dragged into the stick's Plugins folder: PRO1.clap and PRO1/docs/ (the SP-16
# guide and the licenses). The sp16plugins packager makes it and checks that the .clap is a 32-bit ARM ELF file.
set -eu

if [ "$#" -ne 3 ]; then
    printf 'Usage: %s path/to/sp16plugins path/to/PRO1.clap path/to/PRO1-<version>-SP-16.zip\n' "$0" >&2
    exit 2
fi
case "$(basename -- "$3")" in
    PRO1-*-SP-16.zip) ;;
    *) printf 'Name the ZIP PRO1-<version>-SP-16.zip\n' >&2; exit 2 ;;
esac

script_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
binary=$2
output=$3
if [ -e "$output" ]; then
    printf 'Output already exists: %s\n' "$output" >&2
    exit 1
fi

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir "$stage/docs"
cp "$binary" "$stage/PRO1.clap"
cp "$script_dir/README.md" "$script_dir/../LICENSE" "$script_dir/LICENSE.sp16plugins" \
    "$script_dir/CLAP-MIT.txt" "$script_dir/LICENSE.screen" "$script_dir/LICENSE.BarlowCondensed" \
    "$script_dir/../core/fonts/DSEG-LICENSE.txt" "$stage/docs/"
# The DriftOS bundle pins one complete notice file for independently licensed plug-ins.
(
    cd "$stage/docs"
    printf '%s\n' 'PRO1 for SP-16' 'PRO8 DSP and factory bank by mtzvfilm. SP-16 port by hdslave.' \
        'GPL-3.0-or-later' 'Source https://github.com/hdslave/PRO8-SP16'
    for notice in LICENSE LICENSE.sp16plugins CLAP-MIT.txt LICENSE.screen LICENSE.BarlowCondensed DSEG-LICENSE.txt; do
        printf '\n--- %s ---\n\n' "$notice"
        cat "$notice"
    done
) > "$stage/docs/LICENSES.txt"
sh "$1/template/package.sh" "$stage/PRO1.clap" "$stage/docs" "$output"
