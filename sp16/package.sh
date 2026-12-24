#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The SP-16 release ZIP, whose contents are dragged into the stick's Plugins folder: PRO8.clap and PRO8/docs/ (the SP-16
# guide and the licenses). The sp16plugins packager makes it and checks that the .clap is a 32-bit ARM ELF file.
set -eu

if [ "$#" -ne 3 ]; then
    printf 'Usage: %s path/to/sp16plugins path/to/PRO8.clap path/to/PRO8-<version>-SP-16.zip\n' "$0" >&2
    exit 2
fi
case "$(basename -- "$3")" in
    PRO8-*-SP-16.zip) ;;
    *) printf 'Name the ZIP PRO8-<version>-SP-16.zip\n' >&2; exit 2 ;;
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
cp "$binary" "$stage/PRO8.clap"
cp "$script_dir/README.md" "$script_dir/../LICENSE" "$script_dir/LICENSE.sp16plugins" \
    "$script_dir/CLAP-MIT.txt" "$script_dir/LICENSE.screen" "$script_dir/LICENSE.BarlowCondensed" \
    "$script_dir/../core/fonts/DSEG-LICENSE.txt" "$stage/docs/"
sh "$1/template/package.sh" "$stage/PRO8.clap" "$stage/docs" "$output"
