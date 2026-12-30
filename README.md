# Bakugan: Battle Brawlers - Battle Trainer decompilation

A matching decompilation of *Bakugan: Battle Brawlers - Battle Trainer* for the Nintendo DS. Built with the
original compiler, the source reproduces the game's code and data byte for byte.
The source code was written with AI assistance.

**No game content is included.** The repository holds no ROM and no assets; a few library, startup and engine routines
are kept as assembly. To build, you need your own dump of the game; see [INSTALL.md](INSTALL.md).

| Version | Game code | SHA-1 |
| --- | --- | --- |
| USA | `BBKE` | `1a228628834d7925186c3f42aa6a018922d11295` |

## Progress
The section below is recorded from a build (`python3 tools/configure.py`):
`ninja report && python3 tools/progress.py update`.

### USA
<!-- progress:usa:start -->
![USA: function bytes by module](progress/usa/treemap.svg)

| Measure | Progress |
|---|---|
| Matched code | 100.00% (311,460 / 311,460 bytes) |
| Linked code (complete units) | 100.00% (311,460 bytes) |
| Overall accuracy (fuzzy) | 100.00% |
| Matched functions | 1,621 / 1,621 |
| Matched data | 100.00% (525,124 / 525,124 bytes) |
| Linked data (complete units) | 100.00% (525,124 bytes) |

All code is linked from this repository's source and the ROM matches byte for byte.

_Last updated 2026-12-30. Over time: [graph](progress/usa/progress.svg), [`progress/usa/history.csv`](progress/usa/history.csv)._
<!-- progress:usa:end -->

## Documentation
- [INSTALL.md](INSTALL.md): setting up and building
- [CONTRIBUTING.md](CONTRIBUTING.md): repository layout, naming and workflow
- [docs/codebase.md](docs/codebase.md): what is in each folder
- [docs/compiler.md](docs/compiler.md): how the compiler and flags were identified
- [docs/decompiling.md](docs/decompiling.md): workflow, and source patterns that matter for matching
- [docs/main_layout.md](docs/main_layout.md): address map of the main module
- [tools/README.md](tools/README.md): what each script in `tools/` does

## License
The code in this repository is under the [MIT License](LICENSE). It covers nothing of the game itself.

Built with [ds-decomp](https://github.com/AetiasHax/ds-decomp), Metrowerks CodeWarrior for DS run through
[wibo](https://github.com/decompals/wibo), and [objdiff](https://github.com/encounter/objdiff).
