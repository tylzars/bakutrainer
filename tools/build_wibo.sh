#!/usr/bin/env bash
# Builds wibo from upstream source at a pinned commit.
#
# Why: mwcc lays out switch statements by comparing a case density (count / range) against 0.4 in x87 floating
# point. A Windows process starts with 53-bit x87 precision; wibo 1.2.0 and earlier leave the Linux default of
# 64 bits, and a density of exactly 0.4 (12/30, 2/5) then misses the comparison, so a switch with that density
# compiles differently from the original (a C runtime printf formatter and a graphics bank setter were known cases).
# Upstream set the Windows default in commit e8f4795 ("Initialize guest floating-point state explicitly"), after the
# 1.2.0 release; other code compiles identically with either build. Switch back to a release download once one
# contains it.
#
# tools/patches/wibo-tls-get-value-fast.patch: TlsGetValue of an allocated slot below 64 is answered in 32-bit code
# (the guest TEB's TlsSlots) instead of through the 32/64-bit thunk; mwld calls it so often that the thunk took about
# half of a link. The version string gets "-patched.N" so tools/configure.py can tell the patched build apart.
#
# Needs CMake, Ninja, clang, lld and libclang (llvm 17+), plus Python 3 with pip (the `libclang` bindings go into a
# private venv under build/). The venv is made without pip, since Pythons without ensurepip (Ubuntu without
# python3-venv) cannot make one with it; pip installs the bindings into a folder that a .pth file adds to the venv.
# Any failing step stops the script with its message; the build log is build/wibo-build.log.
#
# Usage: tools/build_wibo.sh [output_path]   (default: tools/bin/wibo)
set -euo pipefail

WIBO_COMMIT=420a75b7f80435824c3a633571277f90ae056119

root="$(cd "$(dirname "$0")/.." && pwd)"
out="${1:-$root/tools/bin/wibo}"
work="$root/build/wibo-src"
venv="$root/build/wibo-venv"

mkdir -p "$(dirname "$out")"

if [ ! -d "$work/.git" ]; then
    rm -rf "$work"
    git clone -q https://github.com/decompals/wibo "$work"
fi
git -C "$work" fetch -q origin "$WIBO_COMMIT"
git -C "$work" checkout -q -f "$WIBO_COMMIT"
git -C "$work" apply "$root/tools/patches/wibo-tls-get-value-fast.patch"

fail() { echo "build_wibo.sh: $*" >&2; exit 1; }

if ! "$venv/bin/python3" -c "import clang.cindex" 2> /dev/null; then
    rm -rf "$venv"
    python3 -m venv --without-pip "$venv" || fail "python3 -m venv failed"
    python3 -m pip install -q --target "$venv/libclang" libclang==18.1.1 \
        || fail "pip could not install libclang (needs python3 -m pip and network access)"
    site="$("$venv/bin/python3" -c 'import sysconfig; print(sysconfig.get_paths()["purelib"])')"
    echo "$venv/libclang" > "$site/libclang.pth"
    "$venv/bin/python3" -c "import clang.cindex" || fail "the venv cannot import clang.cindex"
fi

libclang="$(ls /usr/lib/llvm-*/lib/libclang-*.so.1 2>/dev/null | sort -V | tail -n 1 || true)"
cmake_args=(-DPython3_EXECUTABLE="$venv/bin/python3" -DWIBO_VERSION=1.2.0-8-g420a75b-patched.1)
[ -n "$libclang" ] && cmake_args+=(-DLIBCLANG_LIBRARY="$libclang")

# mimalloc writes __DATE__ / __TIME__ into the binary; clang takes them from SOURCE_DATE_EPOCH, so a build in the same
# folder gives the same file (the folder path also enters the binary, through ThinLTO symbol names). 1796535926 is the
# time in tools/bin/wibo g420a75b-patched.1 (sha1 10e72f0a).
export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-1796535926}"
log="$root/build/wibo-build.log"
# The compiler itself: a script named clang earlier on PATH (one that sends the work elsewhere) cannot link here.
for d in /usr/lib/llvm-*/bin /usr/bin; do
    if [ -x "$d/clang" ] && [ -x "$d/clang++" ] && [ -x "$d/ld.lld" ]; then PATH="$d:$PATH"; fi
done
if ! (cd "$work" && cmake --preset release64-clang "${cmake_args[@]}" && cmake --build --preset release64-clang) > "$log" 2>&1; then
    grep -E "error|Error|FAILED|not found" "$log" | head -20 >&2
    fail "the wibo build failed (full log: $log)"
fi
# Replace by rename, so a wibo that is running right now keeps its old file.
cp "$work/build/release64-clang/wibo" "$out.new"
mv -f "$out.new" "$out"
"$out" --version
