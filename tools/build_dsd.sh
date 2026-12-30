#!/usr/bin/env bash
# Builds dsd (ds-decomp) from source with local patches applied.
#
# Why: ds-rom 0.8.0 sizes version-3 ("Korea") banners as 0x1240 bytes, but the
# format (and real ROMs' mastering) uses 0xA40. With the stock binary every
# file in the filesystem lands 0x800 bytes late, so the ROM can't match.
#
# Usage: tools/build_dsd.sh [output_path]   (default: tools/bin/dsd)
set -euo pipefail

DSD_TAG=v0.12.1
DS_ROM_TAG=v0.8.0
export PATH="$HOME/.cargo/bin:$PATH"   # rustup installs cargo there; non-login shells lack it

root="$(cd "$(dirname "$0")/.." && pwd)"
out="${1:-$root/tools/bin/dsd}"
work="$root/build/dsd-src"

mkdir -p "$work" "$(dirname "$out")"

# Patches apply only to a fresh clone: when the patch set or the tags change, start from a fresh clone.
stamp="$(cat "$root"/tools/patches/*.patch | sha1sum | cut -c1-12)-$DSD_TAG-$DS_ROM_TAG"
if [ "$(cat "$work/.patches" 2>/dev/null)" != "$stamp" ]; then
    rm -rf "$work/ds-rom" "$work/ds-decomp"
fi

if [ ! -d "$work/ds-rom" ]; then
    git clone -q --depth 1 --branch "$DS_ROM_TAG" https://github.com/AetiasHax/ds-rom "$work/ds-rom"
    git -C "$work/ds-rom" apply "$root/tools/patches/ds-rom-banner-v3-size.patch"
    git -C "$work/ds-rom" apply "$root/tools/patches/ds-rom-parallel-overlay-compress.patch"
    git -C "$work/ds-rom" apply "$root/tools/patches/ds-rom-fast-match.patch"   # the same matches, found through a hash of three bytes
fi
if [ ! -d "$work/ds-decomp" ]; then
    git clone -q --depth 1 --branch "$DSD_TAG" https://github.com/AetiasHax/ds-decomp "$work/ds-decomp"
    printf '\n[patch.crates-io]\nds-rom = { path = "../ds-rom/lib" }\n' >> "$work/ds-decomp/Cargo.toml"
    git -C "$work/ds-decomp" apply "$root/tools/patches/ds-decomp-main-init.patch"
    git -C "$work/ds-decomp" apply "$root/tools/patches/ds-decomp-section-tail-padding.patch"
    git -C "$work/ds-decomp" apply "$root/tools/patches/ds-decomp-main-exception.patch"
    git -C "$work/ds-decomp" apply "$root/tools/patches/ds-decomp-gap-names.patch"
    git -C "$work/ds-decomp" apply "$root/tools/patches/ds-decomp-main-data.patch"
    git -C "$work/ds-decomp" apply "$root/tools/patches/ds-decomp-dtcm-data.patch"
    git -C "$work/ds-decomp" apply "$root/tools/patches/ds-decomp-arm-halfword-tables.patch"
fi

cargo build --release -q --manifest-path "$work/ds-decomp/Cargo.toml" -p ds-decomp-cli
cp "$work/ds-decomp/target/release/dsd" "$out.new" && mv "$out.new" "$out"   # whole or not at all: a build may be running the old one
echo "$stamp" > "$work/.patches"
"$out" --version
