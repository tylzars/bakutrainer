# Tools
Every script prints its usage with `-h` or says it at the top of the file. The game's settings (versions, compilers,
flags) are in `project.py`.

## Everyday
| Script | Use |
| --- | --- |
| `first_build.py` | From a fresh checkout to a matching ROM in one command |
| `configure.py` | Write `build.ninja`; run it once, and again after adding files |
| `probe_compilers.py` | Compile a function and compare it with the original, with one compiler or all of them |
| `unmatched.py` | List the functions that do not match yet |
| `diff_rom.py` | Say where a rebuilt ROM differs from the original |
| `progress.py` | Record progress and draw the graphs in the README |

## Checks
| Script | Finds |
| --- | --- |
| `check_calls.py` | Matching functions that call or point to the wrong thing |
| `check_callees.py` | Functions, matching or not, that call other functions than the original |
| `check_strings.py` | Matching functions that use another string than the original |
| `check_protos.py` | Calls without a declaration in scope |
| `check_signatures.py` | Declarations that disagree with the definition |
| `check_units.py` | Units whose address range is wrong |

## Linking A Unit
| Script | Use |
| --- | --- |
| `sync_symbols.py` | Give symbols.txt the names the compiled source uses |
| `reorder_functions.py` | Put a file's functions into the original order |
| `data_ranges.py` | Find where a unit's data lies and write its ranges |
| `link_check.py` | Say which units are ready to link, and what stops the others |
| `try_link.py` | Link units in batches and keep those that leave the ROM matching |
| `mark_complete.py` | Mark a unit as linked from source, or undo it |
| `sync_linked_symbols.py` | Bring symbols.txt in line with the linked result |

## Finding A Match
| Script | Use |
| --- | --- |
| `auto_permute.py` | Try every order of the marked declarations of a unit |
| `permute.py` | Try the orders of one function's declarations |
| `permuter.py` | Random search over source transformations |
| `mutate.py` | Search over small source changes |
| `mwcc_trace.py` | Show the compiler's decisions while it compiles a function |
| `data_order.py` | Work out a declaration order for one section |
| `layout_search.py` | Search the order of a file's statics and headers |
| `fix_static_order.py` | Apply an order of statics |
| `fix_layout.py` | Try header orders by compiling them |
| `longmul_scan.py` | Count a 64-bit multiply form that differs between compiler builds |
| `match_external.py` | Find functions of other objects in the ROM |
| `sp_differential.py` | Compare the code of every compiler build |
| `flag_effect.py` | Show what a compiler flag changes |
| `resolve_undefined.py` | Place the symbols that code refers to |
| `rename_sdk.py` | Rename placeholder names |
| `clean_notes.py` | Remove the notes of functions that match now |
| `add_relocs.py` | Write missing relocations |

## Run By The Build
You do not call these yourself.

| Script | Step |
| --- | --- |
| `build_dsd.sh`, `build_wibo.sh`, `patches/` | Build the ROM splitter and the program that runs the compiler, with our patches |
| `download_tool.py` | Fetch the compilers and objdiff |
| `tag_placeholders.py` | Name a second version's placeholders after it |
| `delink_multidef.py`, `mark_data.py` | Prepare the objects split from the ROM |
| `transform_dep.py`, `demote_multidef.py`, `protos_prefix.h` | Finish each compiled object |
| `expand_incbin.py` | Prepare assembly files that include bytes of the ROM |
| `lcf_force_active.py` | Finish the linker script and apply `lcf_edits.txt` |
| `fix_header.py` | Finish the ROM header |
| `objdiff_place.py`, `linked_data.py` | Prepare objdiff's settings and finish its report |
| `objfile.py`, `project.py` | Shared: reading object files, and the game's settings |
