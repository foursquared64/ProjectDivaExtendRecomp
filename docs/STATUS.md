# Status, and how each claim here was checked

Written 2026-12-03. This is the honest state of the Extend port, with the measurement behind each
line. Every number below was measured on this machine against the Japanese v1.01 ISO, from logs in
`build\logs\` and from `allegrexrecomp` running on the game's own executable — not from reading code
and guessing. Nothing here claims the game is playable, because it is not yet.

**One line:** the game boots inside the port, runs 165,344 recompiled functions and 183 firmware
calls, and stops at one memory read that goes through an address that is not data. Nothing is drawn
yet, and that read is the whole reason. Four runtime faults have been found and fixed since, and the
suite is 21 tests out of 21.

## What is in place

| Thing | State | How it was checked |
| --- | --- | --- |
| Repository | HEAD `2c681a7`; submodule `psprecomp` at `d87da65`, four commits past `4dd4242` (`v0.5.0-75-g4dd4242`). The submodule commits are local, not pushed to a fork, so a clean clone still lacks the fixes below | `git log`, `git status`, `git diff --submodule=short` |
| Port diff from the source project | 21 paths, 159 insertions, 96 deletions. All of it is retarget (`ULJM05472` → `NPJH50465`), build guards and the heap top. No game addresses have been moved yet, so none of the source project's features works on Extend | `git diff --stat` |
| Import table | Found by content rather than by section name: 238 distinct firmware calls across 29 libraries, 265 imported functions. The dump's section-name table is all zero, so `.text`, `.sceStub.text*` and `.rodata.sceModuleInfo` cannot be read by name | `allegrexrecomp funcs`, `build\logs\funcs.txt` |
| Code generation | 1,156 files `generated\diva_funcs_NNN.c`, `diva_register.c` 15,374,122 bytes, `generated\` 184.56 MB | `Tools\build.ps1`, sizes counted on disk |
| Compile and link | Clean. `build\game\diva.exe` 56,527,872 bytes, relinked 2026-12-03 22:35 | `build\logs\build_console_relink_hle.txt` |
| Boot | Runs to a single fault: `module 0x00000000..0x005A53E0 entry 0x001C1960 gp 0x00007FF0`, 165,344 functions entered, 183 firmware calls, `bad memory accesses 1`, `unimplemented firmware calls 0`, exit 3 | `build\logs\run_after_hle.txt` |
| Game hooks | None wired (`$Hooks = @()` in `Tools\build.ps1`); the six hook files still carry `ULJM05472` addresses | `Tools\build.ps1`, `src\host\*.c` |

## What the game looks like through the recompiler

From `allegrexrecomp funcs` on `PSP_GAME\SYSDIR\NPJH50465_EBOOT.BIN`, after the module-info scan:

```
code:     0x00000000 + 5,668,276 bytes  (1,417,069 instructions)
seeds:    44,902   functions: 27,360   reached 4,912,612 bytes
indirect: 344 computed-jump sites; 31 tables resolved -> 3,259 targets
imports:  238 distinct firmware calls, 265 functions, 29 libraries
```

The module: name `PdvApp`, entry `0x001C1960`, `gp` `0x00007FF0`, three loadable segments with the
second adding 251 KB of initialised data and a zero-filled block, devkit `0x06030510`. Extend keeps
its art in five CRI CPK archives (`Diva2ExData.cpk` 513,944,760, `Diva2ExSound.cpk` 473,546,072,
`Diva2ExScript.cpk` 8,030,688, `Diva2ExStarting.cpk` 22,664, `Diva2ExUmdData.cpk` 87,449,272), not
the single `DivaDataList.afs` the first Project DIVA used.

## The blocker, stated plainly

The game reads a word at `0x8E90009C`, which is outside PSP memory — `0x8E900098` masks to
`0x0E900098`, 233 MB past the end of RAM — and then jumps to `0x8FB00000`, which nothing owns. The
site is inside the function the recompiler emitted for `0x001F44F4`, between `0x001F45A0` and
`0x001F45B8`: it loads a pointer from `s2 - 29364`, reads a word four bytes past that pointer, adds
392, half-loads a length, reads another word, and jumps to the first with the pointer advanced by the
length — a table-driven call. `s2` is `0x00030000`, so the pointer should have come from `0x0028D2C`.
It did not: watching `0x0028D2C` sees one unrelated write, and scanning all 7,185,664 bytes of the
executable for the little-endian bytes of `0x8E900098` finds six hits, all of them inside code, not
in a data table. `0x8E900098` is itself an unaligned-load opcode (`lwl`), which is consistent with
code bytes being taken as the pointer. One run per 12 seconds gets here; before these fixes the same
run reported 3,663,965,153 bad accesses.

What is **not** the cause, as measured: the unaligned load and store helpers pass their own test,
which checks the `lwr`/`lwl` pair idiom and a store round-trip, so they are not known to be wrong;
the disc is not the cause, because the game got past the UMD drive polling; and the firmware is not
refusing anything, because the last 183 calls all returned, with 0 unimplemented. The register dump
printed at a fault inside a recompiled body is approximate, because guest registers live in C
locals — only a firmware entry sees the authoritative set, so `s2` is the one value trusted here.

## The four fixes since the last status page

Each is a commit in `third_party\psprecomp`, with a test or a measurement in its message.

1. `Map every segment the program headers describe, not just the first` (`4de27b4`). The header size
   and count were read at offset 32, where `e_flags` sits, so a PSP module read `0x3001` as the record
   size and 4258 as the count; the loop then walked one segment of three. `mem_end` `0x00567DB4`
   became `0x005A53E0`, and the first bad write moved from `0x01800000` to `0x005A6000`, which is heap
   the port hands out. `test_module` now carries a second `PT_LOAD` and checks the ends.
2. `A call runs its delay slot first, and a labelled slot is printed even when its branch cannot be
   read` (`abad344`). At `0x001D84C` a `jal`'s slot `0x001D850` is a body of one instruction,
   `ori $a2, $zero, 0x1`, and the callee `memset` took its length from a stale `$a2` — 4.27 GB of
   writes. Running the slot first took the guest's bad-access count from 3,663,965,153 to 1. The other
   half is `0x4579CC`: `blezl $a0, 0x4579D0` sits in nobody's walk, and its slot's slot
   `pref $v0, 22403($a0)` at `0x4579D4` is a label, so the copy of it was never printed while a `goto`
   expecting it was — a compile error, now fixed, still without a synthetic test.
3. `A watch reports the value, who wrote it and the calls behind it, and prints each value once`
   (`c14ff6a`). Watches now print the value, the writing function, its link register and the guest
   calls in flight, and report each distinct value only the first time, up to 24. A fault dumps the 32
   guest registers once rather than per line. This is how the wrong watch address above was noticed.
4. `The recent-call report keeps every firmware call, and two calls Extend makes are registered`
   (`d87da65`). The last 16 calls are kept with their arguments and return values, newest first, and
   `sceImposeSetLanguageMode` (`0x36AA6E91`), `sceImposeGetLanguageMode` (`0x24FD7BCF`) and the
   SysMem `SetCompiledSdkVersion` entry for SDK 6.03.05.10 (`0x1B4217BC`) were registered; unimplemented
   calls for this run went from 2 to 0. The last is registered **unnamed**: the registry checks each
   name against its NID, an emulator's label for that NID does not hash to it, and the dump has no
   function names to correct it with — all 7,185,664 bytes contain 60 `sce*` strings, all library
   names, and none hashes to `0x1B4217BC`. The count list still prints that entry as unimplemented
   because it has no name; that line is a known rough edge, not a missing handler.

## Still open, in the order worth doing

1. **The bad jump.** Why `s2 - 29364` does not hold a pointer to a table. `Tools\claude_consult.ps1`
   is the bridge for this: it gives a model no shell, only the excerpts it asks for, one line per
   request (`EVIDENCE: path first-last`), at most six per turn, under 600 words, ranked hypotheses with
   the cheapest test for each, and one next experiment, ending with a line that says `DONE:`.
2. **Relocate the hooks.** `hooks.c`, `controls.c`, `timing.c`, `song_sort.c`, `module_sort.c`,
   `practice.c` carry `ULJM05472`'s addresses, and `$Hooks = @()` keeps them out of the build until
   they are moved. This is the bulk job, best done by a model reading generated
   code against the game, with the cheap checks done locally rather than by a rebuild.
3. Small known faults, not yet chased: `sp UNBALANCED in 0x003CAA20: +32`, `0x0001D8FC: +48`,
   `0x0001D9AC: +64`, `0x00006E20: +16`; and a start-up spin of about 57 rounds of
   `sceRtcGetCurrentClockLocalTime` with `sceWlanGetEtherAddr` that opens no file and parks no thread,
   while the emulated virtual time only advances on timeouts.
4. Unanswered: base the build on the original `EBOOT.BIN` and let the v1.01 patch land at runtime, or
   bake the patch in. `BOOT.BIN`, `UPDATE\DATA.BIN` and `UPDATE\EBOOT.BIN` as extracted from this ISO
   all begin with 16 zero bytes and have sizes that are exact multiples of 1 MiB, so as extracted they
   are placeholders, not ELFs — that route was tried and is closed until the patch is read from the ISO
   properly.
5. Push `d87da65` to a fork of psprecomp and point the gitlink at it, so a clean clone builds the same
   recompiler. Until then this repository's fixes live only on this machine.

## How to reproduce

```powershell
# from the project folder; PowerShell 5.1 needs the execution-policy flag
powershell -ExecutionPolicy Bypass -File Tools\build.ps1 -Game "<folder holding PSP_GAME>"

# the funcs numbers, using the recompiler the build produced
& "$env:LOCALAPPDATA%\ProjectDivaExtendRecomp\toolchain\Lib\site-packages\cmake\data\bin\cmake.exe" `
  --build build\tests   # then: ctest --test-dir build\tests --output-on-failure  -> 21/21

$R = 'C:\ProjectDiva\ProjectDivaExtendRecomp'; $g = '<folder holding PSP_GAME>'
$env:DIVA_LOG_INDIRECT = '1'; $env:PSPRECOMP_WATCH_READ = '0x8E90009C'
& "$R\build\game\diva.exe" "$g\PSP_GAME\SYSDIR\NPJH50465_EBOOT.BIN" $g `
  "$env:LOCALAPPDATA\ProjectDivaExtendRecomp\data" 12 > build\logs\run.txt
```

`build\` (about 952 MB) and `generated\` (184.56 MB) come from a personal copy of the game, so they
are not committed and must not be shared: no ISOs, EBOOTs, generated modules or key files in the
repository. `keys\` is gitignored; psprecomp does not carry PSP keys.
