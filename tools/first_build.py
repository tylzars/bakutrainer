#!/usr/bin/env python3
"""first_build.py [--compiler PATH]: from a fresh checkout to a matching ROM in one command. Checks that the ROM and every program
the build needs are there, builds wibo and dsd when they are missing, configures, builds, and checks the ROM. It stops at the first
thing that is missing or fails and says what to do; run it again after that, finished steps are not repeated.
--compiler PATH: a folder of installed compilers (1.2/, 2.0/ ..) to link as tools/mwccarm instead of downloading them."""
import argparse
import hashlib
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from project import VERSION, VERSIONS  # noqa: E402

NEED = {"git": "git", "ninja": "ninja-build", "arm-none-eabi-objdump": "binutils-arm-none-eabi",
        "arm-none-eabi-objcopy": "binutils-arm-none-eabi", "arm-none-eabi-c++filt": "binutils-arm-none-eabi"}
FOR_WIBO = {"cmake": "cmake", "clang": "clang", "ld.lld": "lld"}


def step(what: str, *cmd: str) -> None:
    print(f"== {what}", flush=True)
    if subprocess.run(cmd, cwd=ROOT).returncode:
        sys.exit(f"first_build: stopped at: {what}. Fix what the message above says and run this again.")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--compiler", type=Path)
    a = ap.parse_args()
    rom = ROOT / VERSIONS[VERSION]["baserom"]
    missing = []
    if not rom.is_file():
        missing.append(f"your ROM at {rom.relative_to(ROOT)} (see extract/README.md)")
    need = dict(NEED)
    wibo, dsd = ROOT / "tools/bin/wibo", ROOT / "tools/bin/dsd"
    if not wibo.is_file():
        need.update(FOR_WIBO)
    missing += [f"{cmd} (Debian/Ubuntu package {pkg})" for cmd, pkg in need.items() if not shutil.which(cmd)]
    if not dsd.is_file() and not shutil.which("cargo") and not (Path.home() / ".cargo/bin/cargo").is_file():
        missing.append("cargo (Rust, from https://rustup.rs)")
    if a.compiler and not any(a.compiler.glob("*/*/mwccarm.exe")):
        missing.append(f"compilers in {a.compiler} (folders like 1.2/base/mwccarm.exe)")
    if missing:
        sys.exit("first_build: missing:\n  " + "\n  ".join(missing))
    sha1 = ROOT / f"{rom.stem.removeprefix('baserom_')}.sha1"
    if sha1.is_file() and hashlib.sha1(rom.read_bytes()).hexdigest() != sha1.read_text().split()[0]:
        sys.exit(f"first_build: {rom.relative_to(ROOT)} is another ROM than {sha1.name} says")
    if not wibo.is_file():
        step("build wibo (a few minutes, once)", "bash", "tools/build_wibo.sh")
    step("configure", sys.executable, "tools/configure.py", *(["--compiler", str(a.compiler.resolve())] if a.compiler else []))
    step("build", "ninja")
    step("check the symbols", "ninja", "check")
    print("first_build: OK, the ROM matches")


if __name__ == "__main__":
    main()
