# Bug-hunting guideline

The engine is large, written against the disassembly, and it has bugs. The original is the only source of truth. Do not trust the linear disassembly (`disasm/BOSC.X.asm.txt`, made from the image in [disk-image.md](disk-image.md)): data words in front of code make it decode junk and lose sync (0x6F8C data word hid `move.w #$200,$75EC` at 0x6F8E, so the ship spawned outside the cleared start area). Every check below is static or runs the port itself; no emulator is needed. Do not add features or assets that are not in the original.

## Rules
- Port faithfully: same variables, same addresses, same order of operations, same constants. No "equivalent" rewrites.
- A routine is only `@port ... full` after checks A-D below pass for it. `partial` must say what is missing.
- Ignore platform-only code (floppy, CRTC, IOCS plumbing) the port has no use for, but tag it `na`.
- Every bug fix gets one line in [WORKLOG.md](WORKLOG.md). Docs live in `docs/` (index: [README.md](README.md)); the root README stays short.

## A. Rebuild a trustworthy disassembly (do once, redo when tools change)
1. Recursive-descent disassembly from the entry point, every `jsr`/`bsr`/`jmp`/`bra`/`bcc`/`dbra` target, vblank/trap vectors, and every code pointer found in jump tables. Anything not reached is data.
2. Diff it against the linear sweep. Every place where they disagree is a suspect; resolve each by hand.
3. List every call target that lands in the middle of a linear-sweep instruction, or that has a data word directly before it (like 0x6F8C/0x6F8E). Resolve each.
4. List every code region the descent did not reach but that contains valid-looking instruction sequences (computed jumps, tables of routine addresses). Find who jumps there.
5. Apply the relocation table: absolute addresses in operands are relocated, immediates that look like addresses may be addresses.

## B. Per-routine comparison (original vs C, for every routine)
1. Tick every instruction of the original, not just the interesting ones. Straight-line init code at the top of a routine is the usual victim.
2. Write set: extract every memory write (`move`, `clr`, `add`, `sub`, `addq`, `subq`, `or`, `and`, `eor`, `neg`, `lsl`/`lsr`, `bset`/`bclr`, `st`/`sf`, `movem`) with its absolute address, size (.b/.w/.l) and value. Each one must have a counterpart in the C code. Output the list by script and check it off.
3. Read set: every read of a variable must hit the same address and size in C. Check .b/.w/.l, signed vs unsigned (`ext`, `bgt` vs `bhi`, `blt` vs `bcs`, `asr` vs `lsr`).
4. Branches: for every conditional branch, confirm the condition code matches the C comparison and signedness (`bpl`, `bmi`, `bgt`, `bge`, `bhi`, `bcc` ...). `cmp` operand order (`cmp.w d0,d1` means d1 - d0).
5. Arithmetic width: .w operations wrap at 16 bits, `adda.w`/`lea` sign-extend, `muls`/`mulu`/`divs`/`divu` limits and remainder in the high word, `lsl`/`lsr` counts, `swap`.
6. Loops: `dbra` runs count+1 times and ends at -1; check the initial counter and every register the loop leaves modified.
7. Registers that carry values between routines (d0-d7/a0-a6 on return, arguments pushed on the stack, `movem` save lists). Check that the C function takes and returns what the caller expects.
8. Call order: calls inside a routine happen in the original order (map before scatter, clear before draw, and so on).

## C. Variable audit (whole program)
1. Build a table of every absolute variable address (0x0000-0xFFFF range in BOSC.X): who reads it, who writes it, size.
2. Read in the port but never written by it, or written by the original in places the port skips = initialisation bug. Fix first.
3. Written but never read in either: confirm it is really dead.
4. Same address used with different sizes (.b vs .w): check that the C code does the same.
5. Variables that live inside tables (records with stride 0x10/0x14, 17-word base records, 0x8768 slots): check record size, field offsets, number of entries, and clearing ranges (`0x0A22`, `0xA8E0`).
6. Data tables: every table the original reads must be loaded or embedded in the port at the exact address/offset, with the same length and endianness (RDATA.DAT was never loaded, so all enemy velocities were 0). List every `lea`/absolute pointer to a table and verify each one is backed by data.

## D. Data and file audit
1. Every file the original opens (DOS calls) must be loaded by the port; list file, load address, size. Check sizes against the file on disk.
2. Every data file's offsets, header skips and byte order (68000 is big-endian) match what the original does when it reads it.
3. Graphics: tile/sprite size, palette index, flip bits, priority, transparent colour 0, pixel format and nibble order.

## E. Running the port itself (no emulator)
Always run with the debug/trace options of the port; when something looks wrong, trace back to the exact original routine and run B and C on it.
1. Out-of-range access (map, tables, records, files): log it, never silently clamp. Fix the cause, not the access.
2. Uninitialised state: start the game from a fresh state and from a state with garbage in all variables; behaviour at round start must be identical (this finds missing initialisation).
3. Dump the variables listed in section C at round start and compare with the values the original code sets by hand-reading (`move.w #imm, addr` at round start routines 0x9862, 0x9874, 0x6F8E, 0xA8E0, 0x0A22, 0x8870).
4. Replay the same input sequence twice: the output must be deterministic (the original is, apart from its RNG, which must be seeded the same way).
5. Check each scene against the original flow from init: title, attract, intro, blast-off, round, ship lost, respawn, round clear, game over, hi-score, end of set. Walk the state machine against the original jump by jump.
6. Frame timing: counters decremented once per frame, in the original frame tick order (0x9AC8).

## F. Reporting
- `tools/port_coverage.py` counts self-declared tags only. Do not claim a routine is done because of a tag.
- When a bug is found, also look for the same pattern elsewhere (same instruction type, same kind of table, same junk-decode region) before moving on.
