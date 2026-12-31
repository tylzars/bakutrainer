# Codebase
What is where. How to work on it: [decompiling.md](decompiling.md); compiler versions and flags: [compiler.md](compiler.md).

## Top Level
- `src/Main/`: the game, one folder for each area. The game has no overlays: all of it is in the main module.
- `include/Main/`: the headers of the game, in the same folders.
- `libs/`: the libraries the game is linked with; each has its own `include/` and `src/`.
- `config/usa/`: the symbols, the address ranges of the source files (`delinks.txt`) and the relocations.
- `tools/`: the scripts of the build and the checks. `extract/`: where your own copy of the game goes.

## Game
| Folder in `src/Main/` | What it holds |
|---|---|
| `Boot` | the main function |
| `Graphics` | models, textures, drawing |
| `Link` | the wireless link between two consoles |
| `Map` | the floor and the entries of a map |
| `Minigame` | the minigames |
| `Scene` | the scenes, their panels and transitions |
| `Script` | script records |
| `Sound` | the wave and tracker players |
| `System` | startup, shared helpers, decompression, and the engine routines written in assembly |
| `Video` | the audio stream of the videos |

## Libraries
| Folder in `libs/` | What it is |
|---|---|
| `nds` | NitroSDK, one folder for each of its modules |
| `msl` | the C runtime library, with the soft-float and division routines written in assembly |
| `mobiclip` | the Mobiclip video and audio decoder |
| `c` | the standard C headers |

## Where It Lies In The ROM
| Address | What is there |
|---|---|
| 0x02000000 | the secure area: 18 BIOS calls between filler |
| 0x02000800 | start-up code |
| 0x02001000 | four ARM functions of the game, then zeros |
| 0x02003000 | the game, from `main`: mostly Thumb |
| 0x02039dd8 | the glue code of Mobiclip |
| 0x0203b8bc | NitroSDK |
| 0x02048b3c | the C runtime library, up to 0x0204df14 |
| 0x0204e054 | the game's tables, among them the words of the script language |
| 0x02052458 | the Mobiclip decoder and its tables |
| 0x0205f33c | the tables of the libraries |
| 0x02063900 | `.data`, and from 0x02064820 `.bss` |
