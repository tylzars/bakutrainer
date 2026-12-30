# Codebase
What is where. How to work on it: [decompiling.md](decompiling.md); compiler versions and flags: [compiler.md](compiler.md);
the address map of the module: [main_layout.md](main_layout.md).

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
