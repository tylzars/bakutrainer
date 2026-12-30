# Building

## Requirements
- Linux (the build runs the Windows compiler through wibo)
- Python 3.10 or newer with `pip` (`tools/build_wibo.sh` installs the `libclang` bindings with it)
- Ninja and Git
- Rust (`cargo`, from [rustup](https://rustup.rs)) for building `dsd`
- CMake, clang, lld and libclang (LLVM 17+) for building `wibo`
- ARM binutils (`arm-none-eabi-objdump`, `arm-none-eabi-objcopy`, `arm-none-eabi-c++filt`; Debian/Ubuntu
  `binutils-arm-none-eabi`)
- `gdb`, only for `tools/mwcc_trace.py`

## Steps
1. Put your ROM at the path [extract/README.md](extract/README.md) gives and check its SHA-1.
2. Build everything:
   ```shell
   python3 tools/first_build.py
   ```
   It names anything that is missing. The first run builds `wibo` and `dsd` with the patches in `tools/patches/` (a few minutes),
   downloads the CodeWarrior compilers into `tools/`, extracts the ROM, splits it into objects, links it and checks the result
   against `bakutrainer_usa.sha1`. objdiff is downloaded the first time a target needs it (`ninja report`, `ninja objdiff`).
   After that, `ninja` builds what changed, and `python3 tools/configure.py` is needed only when files were added.
3. Enable the repository hooks (the pre-push hook checks that the progress graph matches the current build):
   ```shell
   git config core.hooksPath .githooks
   ```

## Matching The Header
Optional: put your own ARM7 BIOS dump at `arm7_bios.bin` in the repository root and `dsd` writes the header field at
0x6C itself. Without it, `tools/fix_header.py` writes your base ROM's value there and recomputes the header checksum.
Either way the ROM matches.

## Useful Targets
| Command | Result |
| --- | --- |
| `ninja` | Build the ROM and verify its SHA-1 |
| `ninja objdiff` | Write `objdiff.json` for the objdiff GUI |
| `ninja report` | Write `build/usa/report.json` (matching progress) |
| `ninja check` | SHA-1 plus the symbol check |
| `ninja dis` | Disassembly for reading, in `build/usa/asm/` (never committed) |

## If Something Fails
- "missing or not the pinned build": run `tools/build_wibo.sh` again.
- The ROM links but its SHA-1 differs: `python3 tools/diff_rom.py` names the first place that differs.
- A linker or symbol error after pulling: delete `build/usa/delinks/`, then run `python3 tools/configure.py` and
  `ninja` again.
