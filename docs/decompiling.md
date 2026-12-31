# Decompiling
Compiler versions and flags: [compiler.md](compiler.md). Scripts: [tools/README.md](../tools/README.md).

## Workflow
- Every function and all data are in the source and match. A change has to keep it so: `ninja` builds the ROM and compares it
  with the original.
- To see the original code of a function, read the disassembly (`ninja dis` writes it to build/usa/asm/).
- tools/probe_compilers.py compares single functions: mark each one with `// PROBE: <symbol> <module> <address>`, then
  `probe_compilers.py probe.c --unit <source path> --show` uses the compiler and flags the build has for that path.
- When a change breaks the match, `ninja report` writes build/usa/report.json and tools/unmatched.py lists the functions that
  differ.
- A match masks relocated words, so a function can match and still call or read the wrong thing. tools/check_calls.py,
  check_callees.py and check_strings.py find that, and the linked ROM no longer matches.
- Before committing: `ninja check` passes, and the checks above, check_protos.py, check_signatures.py and check_units.py
  report nothing.

## Units
- A unit is one source file with its address ranges (.text and its data sections) in config/usa/arm9/delinks.txt. A
  `// provisional:` comment above an entry says what is unsure about its borders or its name.
- A file defines its functions in address order. `tools/reorder_functions.py <unit> --write` puts them in that order, then
  `--fix-decls <unit>` until the file compiles.
- A .text range starts at a function and is 4-byte aligned at both ends, also where a Thumb function ends on a halfword.
- tools/link_check.py says what stops a unit from linking, tools/try_link.py links units and keeps those that leave the ROM
  matching, and tools/mark_complete.py adds or removes a unit's `complete` line.
- After a unit changed, `tools/sync_linked_symbols.py --write` brings the names in symbols.txt in line with the linked result.
  Never run it after a failed build.
- Three files in config/usa/arm9/ hold what the ranges cannot say: lcf_edits.txt (edits to the linker script) and
  force_active.txt (objects the linker keeps although nothing refers to them), both read by tools/lcf_force_active.py, and
  keep_multidef.txt (which copy of a shared inline function a file keeps, tools/demote_multidef.py).
- The code of `arm_system.c` stands apart from its data in the ROM. `arm_system_slot.c` holds its place, and lcf_edits.txt puts
  the code there.

## Data
- Data goes into C as typed definitions (structs, arrays), no raw byte blobs.
- Data ranges in delinks.txt are written by `tools/data_ranges.py <unit> --write`, never by hand.
- The compiler sorts the objects of a file by size. The order of equal sizes depends on where every object of the file is
  defined, so moving one definition can move data elsewhere: build and compare after it. tools/layout_search.py and
  tools/fix_static_order.py find an order that fits.
- `const` objects go to .rodata, zeros without `const` to .bss and the rest to .data.
- `script_data.c` and `build_info.c` hold data that lies in .text: it stands between `#pragma section` lines.

## Source That Looks Odd
- Some statements look needless: a copy into a local of an enum type, a value that is set and never read, a cast that changes
  nothing. The compiled code or the data order depends on them. Check the ROM after removing one.
- Game code takes `memset` and `memcpy` from `<Main/clib.h>`. From a header named `string.h` the compiler would write small
  calls out in place.

## Asm
- A routine stays asm only where compiled code cannot give the bytes. The comment above it says why.
- The Mobiclip decoder lies in .rodata, among its tables. Every installed compiler puts functions in .text, saves each
  callee-saved register it writes and reaches tables through the literal pool; the decoder does none of that.

## Placeholders
- A member nobody could read yet is called `mUnk_<offset>`, a function `func_<address>`, data `data_<address>`. If you find out
  what one is, give it a name.

## When The Split Goes Wrong
- "dsd finds no function at 0x..": its analysis missed the called function, or took a loop head for one. The call targets then have
  rows in symbols.txt: give each its real size, and join one that is only a loop head to its function.
- The ROM links but differs: `python3 tools/diff_rom.py` names the first place. A Thumb pointer that points further on means a
  function before it has a wrong or zero size in symbols.txt.
- "Inline tables must have a known size" from `ninja dis`: give the data symbol inside the function a size, as in
  `kind:data(word[4])`.
- One word of a table is wrong: dsd took a number for an address. Remove its line from relocs.txt.
