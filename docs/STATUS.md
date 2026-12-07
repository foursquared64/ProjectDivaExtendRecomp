# Status, and how each claim here was checked

## Custom controls

Open **F7 → Recomp Settings** and choose a PSP button under **Controls**. Click its
primary key, alternate key, or controller binding, then press the new input. During
capture, **Delete** clears the binding and **Esc** cancels. **Reset controls** restores
the original keyboard and controller layout. F7 and F11 are reserved for the port.
Assigning an input that's already in use moves it to the selected binding.

Bindings take effect immediately and are saved in the `[controls]` section of
`recomp-host.ini`. The game keeps running with the settings panel open, but it
receives neutral input until the panel closes and the controller buttons are released.

## Audio / visual sync

In **F7 → Recomp Settings**, move **Audio / visual sync** left if the picture is
ahead of the music, or right if the music is ahead of the picture. Each side allows
up to 200 ms. **Reset sync** restores the port's default timing. The setting applies
while the game runs and is saved in `recomp-host.ini`. Visual delay requires OpenGL
and is rounded to available frames. The slider adjusts output timing only. The
game's input judgment still uses its original timing.

## Recomp Settings and English menu guide

While the Extend window has focus, press **F7** to open Recomp Settings. Check
**Show English menu guide**, then press F7 again or click **Close**. The guide appears
beside the game when there is room. It covers the Home menu, the route to Free Play,
the song preview controls and stats, and the autosave notice. The game continues to run
while Recomp Settings is open.

The toggle defaults to off and is saved in `recomp-host.ini` inside the port's data
folder. This is an English reference panel. The in-game text hooks inherited from
Project DIVA 1 still need to be mapped to Extend before the game can replace its labels.

## December 7 gameplay check

- The CRI wave-output thread repeatedly released and reacquired a lightweight mutex while
  the ADX decoder waited. The runtime now yields when releasing a lightweight mutex with
  waiters. The verification run measured peaks of 31,355 in both guest PCM and the host mix
  (out of 32,768). Speaker playback was not checked.
- A saved-profile run reached **Nekomimi Switch (Easy)** from Free Play. Scripted PSP button
  presses produced a `COOL 2` judgment and a score of 15,150 before the capture ended during
  the chart. See `build\logs\playable-chart.err` and `build\logs\playable-chart-frames`.
  Song completion, results, and the rest of the song library still need verification.
- The scheduler, HLE, and emitter tests passed. The scheduler test checks that a blocked
  lightweight mutex waiter is counted and acquires the lock after release.

## December 6 follow-up

- **New Game** originally stayed black with both renderers. PPSSPP proceeds from the same input
  to the save-transfer notices. The recompilation remained in the title's audio-stop check after
  its fade ended. The Extend build now gives that check three seconds before proceeding.
- The timeout build reached the save-transfer screen, created a 285,064-byte system save, and reached
  Free Play. **Nekomimi Switch (Easy)** loaded but stopped presenting frames before the first notes.
  The run submitted 19,173 audio blocks with zero peak at the host input. See
  `build\logs\game-verification.err` for that run.
- The recompiler also preserves fall-through after an indirect call when its continuation starts
  a separate generated function. An emitter regression test covers this case, which previously
  left the guest stack unbalanced during a title restart after skipping the opening movie.
- Leaving **Press Start** idle can enter the opening movie and stall separately. The movie trace
  reached H.264 and ATRAC decoding, then stopped requesting video frames. A trial change to ring
  buffer accounting did not restore playback and was removed. See `build\logs\movie-idle.err`.
- The title tests reported silent host mixes. A fresh boot with the new diagnostics reported 1,695
  guest audio calls and zero PCM peak at both the host input and mixer output over 10 seconds.
  The diagnostics can now distinguish silent guest PCM, muted mixing, and a Windows output error.
- Run `DebugRun.bat` from a built checkout to collect `build\logs\run_user.txt` and periodic
  screenshots under `build\logs\frames`. It locates an extracted Extend game beside the checkout
  or accepts its directory as the first argument. An optional second argument limits the run in
  seconds. Close the game window to finish an untimed run.

Written 2026-12-05. This is the honest state of the Extend port, with the measurement behind each
line. Every number below was measured on this machine against the Japanese v1.01 ISO, from logs in
`build\logs\` — not from reading code and guessing. Nothing here claims the game is playable,
because that has not been tested; what is claimed is that it draws.

**One line:** the game boots, reaches its renderer and draws — a 30-second run produced **6,845
frames, 481,028 GE commands and 95,276 vertices**, with 0 bad memory accesses, one unimplemented
firmware call, and a clean exit; the captured final frame (`last_frame.ppm`, 480×272) has 57,004 of
130,560 pixels non-black.

## What is in place

| Thing | State | How it was checked |
| --- | --- | --- |
| Boot and render | `module 0x00000000..0x005A53E0 entry 0x001C1960 gp 0x0056FDA8`; GL renderer up at scale 3; 686,459 firmware calls in 30 s; frames climb ~1,200 per 5 s; exit 0 | `build\logs\run_fix3.txt`, `run_fix2.txt` |
| Firmware coverage | 1 unimplemented call left in a full run: `0xA1336091`, called once right after GL init, name unknown — no candidate `sce*` name hashes to it yet | run log count table; `Tools\name_funcs.py`-style NID hashing |
| Recompiler fixes | `third_party\psprecomp` at `0d8358a`, nine commits past the pushed `4dd4242`; the four fixes below are the ones that took the run from a crash at 1.5 s to drawing | `git -C third_party\psprecomp log` |
| Build | `build\diva.exe` 52,643,328 bytes, linked 2026-12-05 15:04; 379 generated units under `build\game\generated\` | sizes on disk |
| Input | SDL3.dll fails to load (error 126), so only XInput controllers work; untested | run log warning |
| Game hooks | Still none wired (`$Hooks = @()`); the six hook files still carry `ULJM05472` addresses | `Tools\build.ps1`, `src\host\*.c` |

## The crash that blocked everything, and its fix

Extend links its module at base 0, so guest address 0 is not "null": it holds a real function, the
vaudio/MP3 teardown at `0x00..0x128` (releasing `sceVaudioChRelease`, `sceMp3TermResource`,
`sceMp3ReleaseMp3Handle`). When the game dispatched through a register holding 0 — a null function
pointer, by its own lights — the runtime ran that teardown, whose epilogue `jr $ra` re-dispatched
its own return address of 0, forever. Guest control flow compiles to host calls, so the host stack
overflowed (`0xC00000FD`) about 1.5 s into boot, every run.

The fix (psprecomp `fdd5c4f`): `psp_dispatch` refuses address 0, warns (first 8 times) and counts a
miss. In the run that draws, the guard fired **once** and the game carried on. The same commit
registers `sceKernelWaitSemaCB` (`0x6D212BAC`), which was unregistered and returned immediately
instead of blocking; Extend's streaming producer-consumer pair makes ~12,000 signal/wait calls per
12 s and runs level with it in place.

Two more calls finished the job (psprecomp `0d8358a`): `sceKernelMemset` (`0xA089ECA4`, identified
by hashing the name to its NID) was a stub returning 0 while the game cleared 40 records of 0x70
bytes with it; and `sceDisplayIsVblank` (`0x4D4E10EC`), polled ~42×/s once running, now returns 0
(mid-frame). Before these, a run stalled mid-init with `frames 0` and never called
`sceDisplayWaitVblankStart`; after them, frames count up for the whole run.

## Still open, in the order worth doing

1. **See it play.** Frames are drawn and captured, but nobody has watched the window, pressed a
   button or heard audio. Fix the SDL3.dll load (error 126) so keyboard and non-XInput pads work.
2. **`0xA1336091`.** One call, once, right after GL init, returns 0 today. Identify or document.
3. **The stats line says `ge pixels 0`.** That counter belongs to the software rasterizer; the GL
   path does not feed it. Either wire it or label it, so the stats line stops contradicting the
   captured frame.
4. **Relocate the hooks** (`hooks.c`, `controls.c`, `timing.c`, `song_sort.c`, `module_sort.c`,
   `practice.c`) from `ULJM05472` to `NPJH50465` addresses, then take `$Hooks = @()` off.
5. **Publish.** psprecomp's fixes push to `https://github.com/Rhalekey/psprecomp.git` and the
   gitlink follows; this repository still has no `origin` (the GitHub repo does not exist yet), so
   nothing of the port itself is public.

## How to reproduce

```powershell
$R = 'C:\ProjectDiva\ProjectDivaExtendRecomp'; $g = '<folder holding PSP_GAME>'
$env:DIVA_PROFILE  = "$R\profiles\recommended.ini"
$env:DIVA_LANG_DIR = "$R\lang"
& "$R\build\diva.exe" "$g\PSP_GAME\SYSDIR\NPJH50465_EBOOT.BIN" $g `
  "$env:LOCALAPPDATA\ProjectDivaExtendRecomp\data" 30 *> build\logs\run.txt
# expect: frames counting up every ~5 s, exit 0, and
# "captured ...\data\last_frame.ppm" on the last line
```

If a new fault appears after a rebuild, attribute its addresses with
`Tools\name_funcs.py <exe> <obj...> <hex offsets...>` — exe offsets shift every link.

`build\` and `generated\` come from a personal copy of the game, so they are not committed and must
not be shared: no ISOs, EBOOTs, generated modules or key files in the repository. `keys\` is
gitignored; psprecomp does not carry PSP keys.
