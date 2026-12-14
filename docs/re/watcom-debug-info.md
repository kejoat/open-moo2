# Watcom debug information in `ORION2.EXE`

Status 2026-12-13 (issue #38). Every DOS build of the game EXE carries the linker's **Watcom debugging information**
(format 3.0) appended after the program. This page describes the format as we read it (own words, written from the
public Open Watcom format description and checked against the files), the facts per build, the tools and what the
information gives the code analysis.

Marks: *verified (tool)* = reproducible result of our own parser on the files; *hypothesis* = interpretation not yet
seen in the running game. Nothing here was checked in DOSBox; none of it is a game rule.

**Copyright:** the symbol names, module names and source paths come from the game. They stay in git-ignored local
files (`local/re/watcom-symbols/`, private Ghidra copies) until the owner decides whether and how original names may
appear in public files. This page has counts and layouts only; `labels.csv` keeps our own names.

## Reproduce

```powershell
py -3 -I original/tools/watcomdbg.py <EXE> --summary                      # statistics (default)
py -3 -I original/tools/watcomdbg.py <EXE> --json [--summary]             # whole parse (or the statistics) as JSON on stdout
py -3 -I original/tools/watcomdbg.py <EXE> --csv local/re/watcom-symbols/<build>.csv --lines-csv local/re/watcom-symbols/<build>-lines.csv
py -3 -I original/tools/watcomdbg.py ORION150.EXE --end-offset 2644842 --summary  # block followed by other data (community 1.50 EXE)
py -3 -I -m unittest discover original/tools/tests                         # synthetic tests, no game data
# Ghidra (private project copy, see "Ghidra" below)
powershell -File original\tools\ghidra\run.ps1 -ProjectDir local\ghidra\watcom-dbg -Script ApplyWatcomSymbols.java -ScriptArgs <csv>,merge
```

- `watcomdbg.py` (own code, Python stdlib): exit 0 ok, 1 no Watcom debug information, 2 malformed input or
  usage/IO error (the message names the file offset and the values). `--verbose` logs every section and module.
  `--end-offset N` reads a debug block that ends at file offset N instead of the file end (offsets in the output stay
  file offsets); without it, a file with data after the block fails with a hint to pass the option.
- `--csv` / `--lines-csv` refuse any path inside a git checkout except its git-ignored `local/` folder.
- Symbol CSV columns: `address` (linear, as Ghidra shows it), `segment`, `offset`, `kind` (code/data), `scope`
  (public, static, static_local), `module_index`, `module`, `name`, `size` and `params`/`signature` (only for
  routines with local debug info), `source` (global list or local info).

## Where it is (verified, tool)

The debug information is a block at the very end of the file; the program part (MZ stub, DOS/4G kernel, LE program)
ends where it starts. The DOS/4G loader never reads it.

```
[ program part (MZ + bound LE) ][ language table ][ segment table ][ section 0 ] ... [ section n ][ master header ]
                                ^ file size - debug_size                                           ^ last 14 bytes
```

### Master header (last 14 bytes)

| Offset | Type | Field | Value in all MOO2 builds |
|---|---|---|---|
| 0 | u16 | signature | 0x8386 |
| 2 | u8, u8 | format major/minor | 3, 0 |
| 4 | u8, u8 | object format major/minor | 1, 3 |
| 6 | u16 | size of the language table | 2 (one language) |
| 8 | u16 | size of the segment table | 4 (two segments) |
| 10 | u32 | debug_size: whole block including this header | see the build table |

- **Language table:** zero-terminated language names; a module refers to its language by the byte offset of the
  name. All MOO2 modules have the same single language (C).
- **Segment table:** the distinct segment values of the program, u16 each: 1 and 2.
- **Sections:** one per overlay (MOO2 has only the root section, id 0). The last section ends exactly where the master
  header starts (checked by the parser).

### Section

Section header, 18 bytes: u32 offset of the module class, u32 offset of the global class, u32 offset of the address
class, u32 section size (including the header), u16 section id. All offsets count from the section start and must
ascend (module < global < address < size). Between the header and the module class lie the **demand-loaded** parts:

1. **Demand link table** (right after the header): u32 offsets (from the section start), one per block, in
   ascending order, one contiguous array for all modules and the three kinds (locals, types, lines), plus one final
   entry that marks the end of the last block. Block size = next entry minus this entry. *Verified (tool): in MOO2 the
   array is ordered locals of all modules, types of all modules, lines of all modules, and the final entry equals the
   module class offset.*
2. The blocks: local symbols, type records, line numbers.

**Module class:** per module, in index order (0, 1, ...): u16 language offset, three demand entries (u32 offset of
the module's first link table entry, from the section start; u16 number of blocks) for locals, types, lines, then a
length-prefixed name (the source path given to the compiler).

**Global class:** per symbol: u32 offset, u16 segment, u16 module index, u8 kind, length-prefixed name. Kind bits:
1 = static (module-local), 2 = data, 4 = code. This is the linker's map: every public symbol plus the statics the
compiler reported.

**Address class:** per segment a header (u32 start offset, u16 segment, u16 count; bit 15 of the count marks data
outside all overlays), followed by `count` entries of u32 size and u16 module index. The entries cut the segment
into consecutive module pieces. Line numbers refer to these entries by their byte offset inside the address class.

### Local symbols (per module, demand block)

Records with a length byte (counting itself) and a code byte (class in the high nibble):

| Code | Record | Fields after the code |
|---|---|---|
| 0x10 / 0x12 | module variable (16/32-bit address) | address (offset u16/u32, segment u16), type index, name |
| 0x11 | local variable | location expression, type index, name; belongs to the last routine or block before it |
| 0x13 | module variable by location | location expression, type index, name |
| 0x20 / 0x23 | nested block (16/32-bit) | start, size (u16/u32), u16 offset of the parent record in this block |
| 0x21, 0x22 / 0x24, 0x25 | near/far routine (16/32-bit) | block fields, u8 prologue size, u8 epilogue size, return address offset from (E)BP (u16/u32), type index, return value location, u8 count + register parameter locations, name |
| 0x26 | member scope (C++) | parent, class type, optional object pointer |
| 0x30, 0x31, 0x32 | new base | segment increment / base address (32-bit / 48-bit pointer); routine and block starts are relative to the last base |

*Verified (tool):* the 32-bit block and routine records keep a **u16** parent offset; a return value location of a
single 0x00 byte means "none" (routines returning nothing).

**Location expressions:** one entry, or (first byte >= 0x80) a list of `first - 0x80` bytes of entries. Entry classes:
0x1n (E)BP offset (byte/word/dword), 0x2n constants and fixed addresses, 0x3n several registers (n+1 register bytes,
low part first), 0x4n one register (numbers 0-15), 0x5n return-area pointers, 0x6n stack operators (indirection,
zero extension, make far pointer, add, ...). Register numbers: 0-7 byte registers, 8-15 16-bit registers, 16-19
segment registers, 20-27 FPU stack, 28-35 EAX, EBX, ECX, EDX, ESI, EDI, EBP, ESP, 36-37 FS, GS.

### Types (per module, demand block)

Same record framing. Each record except struct fields, enum constants, procedure continuation, the cue-table pointer
and the end marker gets the next **type index** (from 1). Index encoding in other records: one byte below 0x80, else
two bytes with the high byte first and bit 7 set. *Verified (tool): the cue-table pointer (0x13, always the first
record) takes no index; with it counted, the standard typedefs would point to the wrong scalar types.*

Kinds: 0x10 scalar (class and size in one byte: low nibble size-1, then integer/unsigned/float/void/complex), 0x11
scope (struct/union/enum tag kind), 0x12 name (typedef or tag: scope index, type index), 0x13 cue table offset, 0x14
end of types, 0x2n arrays, 0x3n subranges, 0x4n pointers (0x46 = 32-bit near), 0x5n enum list and constants, 0x6n
struct list (field count, optional byte size) and fields (offset, type, name; bit fields), 0x7n procedures (return
type, parameter count, parameter types), 0x8n character blocks.

**Special line table:** behind the end record of a module's types; the cue-table record holds its offset from the
start of that types block. Layout: u16 cue count, cues (u16 cue, file number, line, column), u16 file count, u16
offsets into the following table of zero-terminated source file names. File 0 is the module's own source; the others
are the included headers.

### Line numbers (per module, demand block)

Line segments: u32 offset of an address-class entry (the module piece the code lies in), u16 count, then `count`
pairs of u16 line and u32 code offset from the start of that piece, ascending. A line number with bit 15 set is a
cue into the special line table (file and line come from the cue entry: `line + cue - entry cue`).

## Addresses (verified, tool)

A symbol's segment is the **LE object number** and its offset is the offset inside that object, so the linear
address as Ghidra shows it is `object base (from the EXE's own LE object table) + offset`. Checked against our known
addresses: the random number routine 0x1247A0, the RNG state 0x1B1E34, `main` 0x10018, the LBX loader 0x126CEB and the
C run-time routines of `labels.csv` all sit exactly on a symbol of the matching kind. Of the six rule tables of
[`rule-tables.md`](rule-tables.md), four start exactly on a data symbol, two lie inside a larger data symbol (at +0x18
and +0x58). The address class covers the code object byte for byte (1.31: 374 module pieces, 0x158695 bytes = the
object size); in the data object it covers 0x53150 of 0x5dcd0 bytes (the rest is probably the stack and uninitialised
tail, *hypothesis*).

For 1.40b23 the tool uses that EXE's own object table (data base 0x178000), so its data symbols come out at the 1.31
address + 0x8000, as known from [`exe-diff-131-140b23.md`](exe-diff-131-140b23.md). The code appended by the 1.40 patch
has no symbols: the patch left the debug information of the base build untouched.

## Per build (verified, tool)

| Build | EXE SHA-256 | EXE size | Program part | Debug info | Debug info SHA-256 | Modules | Globals | Code (static) | Data (static) | Routines | Blocks | Local vars | Module vars | Type records | Line entries |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1.1 | 88015c27 | 2,593,723 | 2,091,725 | 501,998 | 046eb5fa | 385 | 8,407 | 5,650 (1,459) | 2,757 (753) | 814 | 23 | 4,190 | 449 | 2,834 | 15,212 |
| 1.30 (de box) | cd74a426 | 2,606,616 | 2,097,101 | 509,515 | 2a9142db | 388 | 8,622 | 5,664 (1,431) | 2,958 (936) | 815 | 23 | 4,196 | 450 | 2,845 | 15,258 |
| 1.31 en / fr | 4e11be14 / f9006a4e | 2,612,010 | 2,102,981 | 509,029 | 4afb0ce6 | 388 | 8,598 | 5,639 (1,438) | 2,959 (935) | 816 | 23 | 4,197 | 451 | 2,850 | 15,271 |
| 1.31 de (official German) | e38efc27 | 2,612,010 | 2,102,981 | 509,029 | bed1d054 | 388 | 8,598 | 5,639 (1,438) | 2,959 (935) | 816 | 23 | 4,197 | 451 | 2,850 | 15,271 |
| 1.40b23 (community) | 7ae2ac2e | 2,644,842 | 2,135,813 | 509,029 | 4afb0ce6 | same as 1.31 en/fr | | | | | | | | | |
| 1.2 (`v1.2` copy) | 2c37b770 | 2,096,845 | - | none | - | the EXE is truncated (tail missing), so the master header is gone | | | | | | | | | |

- Every build: format 3.0 / object format 1.3, one section, one language, segments 1 and 2. All globals have the code
  or the data bit; 48 modules carry locals and types, 51 carry line numbers (15,271 entries in 50 source files in
  1.31), 131 struct types with 1,048 fields, 2 far routines, 489 routines with register parameters.
- **1.31 en, 1.31 fr and 1.40b23 have byte-identical debug information**; the English EXE differs from the French one
  only in the two language bytes, and 1.40b23 is built on that layout.
- **The German 1.31 is a separate link:** same symbols, same modules, same data addresses, but 5,346 code symbols sit
  5 to 28 bytes lower than in the English build. The symbol list maps functions between the two layouts directly.
- **Across versions** the names map functions between builds: 1.30 -> 1.31 keeps 8,459 symbols (171 gone, 148 new),
  1.1 -> 1.30 keeps 8,319 (95 gone, 311 new). The data object of 1.1 has a different base (0x160000), see
  [`rule-tables.md`](rule-tables.md).

## What the information contains (verified, tool; interpretation hypothesis)

- **Global names for the whole program** (the linker map): about 5,640 code and 2,960 data symbols in 1.31. Module
  names are source paths; by their folders the 388 modules fall into: 133 game modules (about 1.0 MB, 74 % of the code
  object), 48 C and 10 assembler modules of the developer's own support library (graphics, sound, animation, fonts,
  input, memory, archive files; about 0.2 MB), modules of three third-party libraries (audio, video playback, serial
  communication) and about 150 small modules of the Watcom C run-time.
- **Full debug information (locals, types, line numbers) only for the 48 support-library C modules** (plus line
  numbers for 3 audio-library modules). The game modules were compiled without it: for them the debug information is
  names, module membership and the address ranges only.
- **Calling convention, verified from the routine records:** register parameters in the order EAX, EDX, EBX, ECX
  (144 routines with four, 80 with three, 91 with two, 173 with one), return value in EAX, AX or AL; one interrupt-style
  callback uses EAX, EBX, ECX, EDX. Routine records also give prologue/epilogue sizes and the exact routine size.
- Name style: register-convention functions end with `_`, data and stack-convention names start with `_` (Watcom
  default decoration). About 125 code-object symbols are data tables placed in the code object or assembler entries.

## Ghidra (private project copy; tool results)

`original/tools/ghidra/ApplyWatcomSymbols.java <symbols.csv> [dry|merge]` applies the CSV to the open program (all
names with source type IMPORTED): renames functions at symbol entries (default/analysis names only), creates
functions at code symbols where Ghidra disassembled code or, for register-convention names, at undefined bytes;
other code-object names and all data symbols become labels; aliases (up to three names on one address, 39
addresses; *hypothesis:* empty or tail-calling functions placed right before their target) get one function name
(public before static) and labels. `dry` only counts. `merge` also repairs the
function bodies (below). Work only on a private copy, e.g. `local\ghidra\watcom-dbg\` (`run.ps1 -ProjectDir`).

Results on a copy of `moo2_v131` (1.31, 5,402 functions):

| Step | Functions | With a symbol name | Without a symbol at the entry |
|---|---|---|---|
| before | 5,402 | - (4,570 entries sit on a code symbol, 84.6 %) | 832 |
| names applied | 6,297 | 5,459 (4,571 renamed + 895 created: 268 at disassembled code, 627 at undefined bytes) | 832 |
| `merge` | 5,569 | 5,465 | 104 |

- **Our import pipeline splits functions** (found with the symbol sizes): 741 of the 832 unnamed functions start 2 to
  15 bytes behind a symbol; 736 of the 832 have no references. They are the function seeds placed behind the
  stack-check prologue (`push size; call stack_check` and the register pushes). `merge` removes such unreferenced
  starts less than 32 bytes behind a named entry (728 removed, 12 with references kept).
- **About 4,000 calls carried a CALL_RETURN flow override** (call treated as call-and-return), among them the call
  to the stack check in every checked function, so the named function's body ended right after its prologue.
  `merge` clears the override where the callee is a returning function (4,011 cleared) and refits the bodies of all
  named functions. Effect: routines whose Ghidra body matches the debug size within 10 %: 33 of 816 before, 730 after;
  share of the address span between consecutive code symbols covered by the named function's body: 54 % -> 84 %.
  Cause in the pipeline: *hypothesis* (an analyzer sets the overrides while the wrong non-returning flags are still
  set; `ClearNoReturn.java` clears the flags but not the overrides). Both are fixed in the import pipeline since #42 (see [`ghidra.md`](ghidra.md)); `merge` stays for old copies.
- `labels.csv` (35 rows that apply to 1.31): 29 addresses sit exactly on a symbol, 27 of them with a matching role;
  6 lie inside a symbol (1 intended interior label, 2 wrapper entries placed after the stack-check prologue, 1 field of
  a larger structure, 2 table starts inside a larger data symbol). The per-row list stays local.

## Open points

- Owner decision: may original names (symbols, module names) appear in public files (`labels.csv`, docs, remake code)?
- Done (#42): pipeline fixed, shared projects rebuilt, coverage numbers re-run ([`ghidra.md`](ghidra.md)); routine
  prototypes (register parameters, return location) and 73 named struct types applied to 1.31 with
  `original/tools/watcomtypes.py` (export, local) + `ApplyWatcomPrototypes.java`. The game modules need own prototypes.
- Not parsed into Ghidra yet: local variables, enums, line numbers (available in the JSON output).
