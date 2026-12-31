# Compiler

## Result
| Code | Compiler | Flags | Proof |
| --- | --- | --- | --- |
| Game code (`src/`) | 2.0/sp2p3 | `-O4,p -ipa file -inline on,noauto -enum int -char signed -str reuse -RTTI off -Cpp_exceptions off`, with `-thumb` | every function and all data match; no 1.2 build gives any of 16 Thumb functions, every 2.0 build gives 15 |
| NitroSDK (`libs/nds/`) | 2.0/sp1p5 | `-O4,p -ipa file -enum int` | 2.0/base misses `DC_FlushAll` and others, sp2p3 and sp2p4 miss `SND_CommandInit` |
| C runtime (`libs/msl/`) | 2.0/sp1p5 | as NitroSDK, with `-char signed -Cpp_exceptions on` | 11 functions match only with signed `char`; the exception index at 0x0204df1c lists its non-leaf functions |
| `rt_global_ctors.cpp` in `libs/msl/` | 2.0/sp1p5 | the same, as Embedded C++ (`-lang=ec++`) | plain C++ gives `operator delete` a frame that the ROM does not have |
| Mobiclip glue code (`libs/mobiclip/`) | 2.0/sp2p3 | as the game code, C++ | matches; `PlayerDecodeFrame` needs signed `char` |

`PATH_COMPILERS`, `PATH_DROP_FLAGS`, `PATH_ADD_FLAGS` and `PATH_CPP_DIALECT` in `tools/project.py` are the settings the build
uses.

## Method
- Small functions are written as plain C or C++ and compiled with every installed build and flag set; a function
  matches when its bytes equal the ROM's with only relocated words masked (`tools/probe_compilers.py`).
- A miss that every build shares is a spelling of the source, not a compiler signal.
- Game code and each library are identified on their own: they are often built with different compilers.

## What Tells Them Apart
- A 64-bit product with a value whose high word is 0: 2.0/base to sp2 also multiply by that 0, sp2p2 and later do not. The
  ROM never does (`tools/longmul_scan.py`). Only ARM code shows it: Thumb code calls a helper.
- An object of 64 bytes or more that the file itself defines: sp2p3 and sp2p4 give it a section of its own, sp2p2 and earlier do
  not and load its address from two literal pool words. `StopVideo` loads `gVideoState` from one.

## Flags
| Flag | Proof |
| --- | --- |
| `-O4,p` | `-O4,s` and `-O2` miss 14 of 26 functions |
| `-ipa file` | `DrawPageViewerButtons`, `RemoveLeastRecentCacheEntry` and `FindCachedFileSize` match as C only with it |
| `-inline on,noauto` | `auto` inlines calls inside a file that the game makes, as in `StartFade` and `RandomRange` |
| `-str reuse` | three functions share one `"+%d"` and one `"-%d"` |
| `-interworking` | `AreScreensOff` and `ConnectCommAsChild` miss without it |
| `-proc arm946e` | `arm9tdmi` misses 18 of 26 functions |
| `-thumb` | most game code is Thumb; `#pragma thumb off` and `#pragma thumb on` stand around an ARM function in such a file |

## Not Separated
- Game code: 2.0/sp2p3 and sp2p4; sp2p3 is in use. sp2p2 is ruled out only if `gVideoState` belongs to the file of `StopVideo`.
- Game code: `-O3,p` and `-O4,p`; `-enum int` and `min`; `-char signed` and `unsigned`; the default inlining and `on,noauto`.
- NitroSDK and C runtime: 2.0/sp1 to sp2p2; sp1p5 is in use.
