# Project Diva Extend Recomp: how to install and build

**This is a work in progress: the game loads inside the PC build but does not draw anything yet, so there is nothing to play.** What works, what does not and the current blocker are in [docs/STATUS.md](docs/STATUS.md). The build steps below are current; the sections about playing describe what the project this one was ported from achieves, and have not been confirmed on Extend.

This project runs *Hatsune Miku: Project DIVA extend* (PSP) natively on PC. It includes nothing from the game: each person uses their own copy, and the PC version is generated on their own computer. Do not share the game's files or anything the build generates from them.

**Made with AI:** this project is made with the help of AI (Claude, by Anthropic), following the method of the [Project DIVA Recomp](https://github.com/Rhalekey/ProjectDivaRecomp) project it was ported from, whose author also credits AI. The full notice, including how companies connected with the game can reach me, is in the [README](README.md#made-with-ai-and-a-note-to-rights-holders).

What the original project changed is in the [changelog](CHANGELOG.md).

## What you need

- Windows 10 or 11.
- The game's ISO: Japanese, **NPJH50465 v1.01**, the PlayStation Network edition. The build script checks its version by hash, so another version or a differently patched copy will be refused.
- The [PPSSPP](https://www.ppsspp.org/) emulator, only for step 2.
- [Git](https://git-scm.com/downloads), only for step 1.
- [Python](https://www.python.org/downloads/). On the first screen of its installer, tick **Add python.exe to PATH**.
- Internet during installation, to download the compiler, SDL, FFmpeg, controller support and the dictionary for romaji lyrics.
- About 2.5 GB free besides the ISO (the compiler and libraries take about 0.6 GB in your App Data folder, the build about 1 GB in the project folder, the extracted game data about 0.5 GB), plus 1.8 GB more if you keep the ISO where the build can reach it.

## 1. Download the project

In a folder with a simple path, such as `C:\ProjectDiva`, run:

```
git clone --recursive https://github.com/<your-username>/ProjectDivaExtendRecomp.git
```

GitHub's "Download ZIP" button will not work, because it leaves out the recompiler, which is in a submodule.

## 2. Get the game's executable out of the ISO

The executable inside the ISO is encrypted, and the project needs the open version.

1. In PPSSPP, go to **Settings > Tools > Developer tools** and turn on **Dump Decrypted EBOOT.BIN on game boot**.
2. Open the game, wait for the first screen to appear, and close it.
3. The file is in PPSSPP's memory stick folder, in `memstick\PSP\SYSTEM\DUMP`, with `NPJH50465` in its name. Copy it into `PSP_GAME\SYSDIR\` of the folder you give the build.

Menu names can vary with PPSSPP's version and language. If you cannot find the option, look for "Dump" in the developer tools.

**A note on what that dump is and is not.** It is a plain, open executable, and the build accepts it, and it is what the current `Tools\build.ps1` expects. But PPSSPP writes it without the module's tables of firmware calls, and a PSP game cannot start its own threads without those tables. That is why the game loads and then does nothing, and this project is moving to recovering the tables by decrypting the ISO's own `EBOOT.BIN` instead, which keeps them. Until that lands, follow this step as written; [docs/STATUS.md](docs/STATUS.md) says where the change stands.

## 3. Build

Double-click **`Install.bat`**, or run the script yourself:

```
powershell -ExecutionPolicy Bypass -File Tools\build.ps1 -Game <folder holding PSP_GAME>
```

It asks for the ISO and the executable from step 2, checks both, installs a compiler once into `%LOCALAPPDATA%\ProjectDivaExtendRecomp`, generates C from the executable, builds `build\game\diva.exe`, links it against SDL and FFmpeg, and then runs the result for a short time to see how far the game gets.

Compiling is slow, and it is normal for it to seem stuck: generating the C alone writes about 180 MB of it, in 1,156 files. It happens once; later builds only regenerate when the executable, the recompiler or the list of hooks has changed.

Logs go to `build\logs\`, and the last frame drawn, if any, to `build\`.

## 4. Run it

Double-click **`Play.bat`**. Right now this starts the host with the game module inside it: the window appears, the frame clock runs at the PSP's 60 fps, and nothing is drawn yet, for the reason in step 2.

The keys the host maps, as set by the project this one was ported from. These bindings are wired by code that has not been confirmed on Extend, so they may not all respond yet:

| Keyboard | PSP button |
|---|---|
| Arrows | D-pad |
| X | Circle (confirm) |
| Z | Cross (cancel) |
| A | Square |
| S | Triangle |
| Q and W | L and R |
| Enter | Start |
| Backspace | Select |

F11 or Alt+Enter switches between the window and full screen.

Xbox, PS4 and PS5 controllers and Nintendo's Pro Controller should work over USB or Bluetooth, as should many others. If one is on USB and does not respond, try a rear port. With more than one connected, they all work at once, as if they were one.

Buttons go by position, not by what is printed on them. The bottom button is always the PSP's Cross: A on Xbox, ✕ on PlayStation and B on Nintendo.

## If something goes wrong

Open an [issue](https://github.com/Rhalekey/ProjectDivaExtendRecomp/issues) saying what you were doing, with the files `build\logs\build.txt` and `build\logs\run.txt`, from the project's folder. Your home folder is written as `%USERPROFILE%` in them, so your user name does not show in those paths, but give them a look first if you prefer. Never attach the game's files.

| What appears | What to do |
|---|---|
| `Python not found` | Install Python, ticking **Add python.exe to PATH**, and open the installer again |
| `This ISO is not the pinned extend NPJH50465 v1.01` | Your copy is another version or is patched. The build names the hash it wanted and the hash it found |
| `This executable is not the decrypted one of NPJH50465 v1.01` | Choose the file from step 2, not the `EBOOT.BIN` from the ISO |
| A controller does not respond | Try another USB port |
| `An Application Control policy has blocked this file`, or the installer warns about Smart App Control | See below |

### Windows blocking the game

The game is compiled on your PC and has no digital signature, and Windows 11's **Smart App Control** blocks programs like that. To check, run this in PowerShell:

```powershell
(Get-MpComputerStatus).SmartAppControlState
```

- **`On`:** it is blocking the game. To play on this PC, it has to be turned off in **Windows Security > App & browser control > Smart App Control settings**. **That decision is yours:** it is a system protection, and in many versions of Windows it can only be turned back on by reinstalling Windows. Read the warning before confirming, or use another PC.
- **`Off`:** the cause is something else, such as a company or school policy. In that case, talk to whoever manages the PC.

Your saves, once the game gets as far as saving, are in `%LOCALAPPDATA%\ProjectDivaExtendRecomp\data\ms\PSP\SAVEDATA`.
