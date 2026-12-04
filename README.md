# Project Diva Extend Recomp

Static recompilation of *Hatsune Miku: Project DIVA extend* (PSP, NPJH50465 v1.01) to run natively on PC, built so that mods are easy to create. It is a port of [Project DIVA Recomp](https://github.com/Rhalekey/ProjectDivaRecomp), which recompiled the 2008 game and is fully playable. This project aims at its 2011 sequel, which shares that project's engine, formats and structure, so most of the machinery came across unchanged.

**Status: building and running, not playable yet.** The PC build compiles from Extend's own executable, the game module loads inside it, and the host drives its clock at 60 fps — but the game never reaches its renderer, so nothing is drawn. The reason is known and written up in [docs/STATUS.md](docs/STATUS.md): PPSSPP's dump lost the module's table of firmware calls, so every system request the game makes is currently a no-op, and the table has to be recovered before the game can start its own threads. What works, what does not and the plan, with the measurements behind each claim, are there.

What has changed is in the [changelog](CHANGELOG.md). To install and play, see [INSTALL.md](INSTALL.md).

## Before you play: set Note timing

**This is strongly recommended.** Sound and picture take a moment to reach you on a PC, and that moment differs from one computer, monitor and pair of headphones to another. Until it is set, your presses can count as late even when they feel right, which makes Cools and long combos harder than they should be.

1. Play one song all the way through, following the sound.
2. In the main menu, open **Options** and go to **Note timing**. Its description says how late or early your presses were in the last song.
3. Press left or right until it says **on time**, then play again.

Check it again if you change your headphones, speakers or monitor. Bluetooth headphones in particular can add a lot. This setting is in the recommended edition, which is the default.

## What the code already carries

Everything below comes from the Project DIVA project this one was ported from, where it is finished
and working. On Extend it is in the tree but **unconfirmed**: its game-side addresses are still the
2008 game's, and none of the hooks are wired (`$Hooks = @()` in `Tools\build.ps1`), so nothing here
has been seen to work on Extend yet. Dates and details of the original are in [CHANGELOG.md](CHANGELOG.md);
the current state is in [docs/STATUS.md](docs/STATUS.md).

**Picture**
- Resolution from 1x to 8x the PSP's, window, borderless or full screen, and smoothing on or off.
- The image fits any window shape, from 4:3 to 32:9, with no stretching: more of the 3D scene shows, and the HUD and menus keep to the window's corners.
- A blurred copy fills what the game never drew in wider windows, and can be turned off.
- 60 fps in songs, where the PSP ran them at about 30.

**Redrawn**
- The song screen's HUD, notes and targets, and the menus' pieces in every language, Japanese included, as vectors at four times the size.
- The title screen's logo and menu, the card before a song and the results screen.
- The song screen's hit effects, drawn from shapes and gradients.
- Letters spaced by their real widths, from a free font or one of your own.
- New screens for the language, the confirm button, the button icons, the notes and the controls.

**Playing**
- **Note timing**, measured by each song, so that presses on time count as on time. Each song also learns its own correction as you play it.
- Buttons are read about once a millisecond, and a press counts when it was made, not at the game's next frame.
- **Practice** with Start in the Free Play song list: a song cannot be failed and nothing is kept from it.
- **Mute on miss** can be turned off, so a missed note no longer silences the singing.
- **Background dim** for songs.
- Notes as PlayStation shapes, Xbox or Nintendo letters, or arrow keys, with targets in the same shape.
- The d-pad, the arrow keys and the stick can hit notes too.
- **Quick restart** with L and R together.

**Controls**
- Keyboard and controller buttons can be changed, with a second key for each.
- Xbox, PlayStation, Nintendo and other controllers, all at once.
- The confirm button, Circle or Cross, and the buttons' icons, PlayStation or A, B, X and Y, by where each button is.

**Menus**
- The Free Play songs can be sorted with Select by name, best score, BPM or last played; the modules by name, those obtained or last played in.
- L and R in the song list change the module worn, and Miku behind the menu changes into it.
- Kagamine Rin's and Len's songs can be sung in the module worn, which the original game does not allow.
- Discord's status shows what you are playing.

**Rhythm Game Edit**
- Edits made with your own music, put in `%LOCALAPPDATA%\ProjectDivaExtendRecomp\data\ms\MUSIC`: MP3, and also M4A, AAC, Ogg, Opus, FLAC, WAV or WMA.
- Edit data saved, loaded and deleted by slot, as on the PSP, and named with an on-screen keyboard or by typing.
- **Export song** writes an Edit's song and its Edits to a zip, and a zip put in `Import` is brought in.

**Ad Hoc**
- Ad Hoc's Send Data and Receive Data work between computers on the same local network, or between two copies of the game on one computer, with no PSP wireless. The first time, allow `diva.exe` on private networks when Windows asks. As on the PSP, an Edit made with a song from the Memory Stick needs that song on the computer that receives it too.

**Languages and mods**
- English, German, French, Spanish and Italian, besides the game's Japanese, with song names and lyrics in romaji if wanted.
- Mods as folders of files that replace the game's, with nothing on disk changed.
- **Note skins**: folders of pictures in `mods\notes`, chosen in Options > Notes.
- **Module skins**: models of your own in `mods\modules` (IGB, binary FBX or PMX), worn over one of the game's modules and converted as the game starts.

## Suggestions welcome

I am accepting suggestions for things to add to the game. If there is something you would like to see, [open an issue](https://github.com/Rhalekey/ProjectDivaRecomp/issues).

## Found a bug?

Please report it. [Open an issue](https://github.com/Rhalekey/ProjectDivaRecomp/issues) saying what you were doing and what happened, with a screenshot if it helps. If the game failed or crashed, attach `build\logs\build.txt` and `build\logs\run.txt` from the project's folder. Your home folder is written as `%USERPROFILE%` in them, so your user name does not show in those paths, but give them a look first if you prefer. Never attach the game's files.

## Made with AI, and a note to rights holders

I made all of this project with AI (Claude, by Anthropic): the code, the tools, the translations and this documentation. I directed it and tested it, but I did not write it by hand, so expect mistakes.

I have tried to keep everything from the game out of this repository. If I have accidentally violated any right or broken any law, any company connected with the game can contact me by [opening an issue](https://github.com/Rhalekey/ProjectDivaRecomp/issues), and I will cooperate.

## You need your own copy of the game

This repository contains no game files, no assets and no code generated from the game, and it will not accept any. You must supply a legally obtained copy and dump it yourself.

The expected input is the decrypted executable, which can be dumped with PPSSPP.

## Building

Windows only for now. You need Python 3 and your dump, with the decrypted executable saved as `PSP_GAME\SYSDIR\NPJH50465_EBOOT.BIN`.

```
git clone --recurse-submodules https://github.com/Rhalekey/ProjectDivaRecomp.git
powershell -ExecutionPolicy Bypass -File Tools\build.ps1 -Game <folder holding PSP_GAME>
```

The script installs a compiler once into `%LOCALAPPDATA%\ProjectDivaExtendRecomp`, generates C from your executable, builds `build\game\diva.exe` and runs it for 60 seconds. Logs and the last frame go to `build\`. The generated code is derived from your copy of the game, so it stays in `build\` and must not be shared.

To play, double-click `Play.bat` once it is built. For development, a `dev.ini` file in `%LOCALAPPDATA%\ProjectDivaExtendRecomp` turns on test switches, such as a life gauge that stays full, as `src\host\settings.c` explains. Without that file they are all off, and `Play.bat` ignores it.

## Graphics

The recommended edition adds a **Graphics** row to the main menu: display mode (window, borderless or full screen), resolution (1x to 8x), smoothing, image shape (bars, crop or extend), blur and the frame rate counter. F11 or Alt+Enter switches between the window and full screen.

**Blur** fills the parts of a wider window that the game never drew with a blurred copy of the picture beside them. In a 16:9 window nothing is wider than the game's own picture, so the blur does nothing useful there and only costs time on the graphics card. **If you play in 16:9, turning Blur off is strongly recommended.** Keep it on for wider windows, such as 21:9 or 32:9.

The frame rate cannot be chosen yet: the game's speed follows its refresh rate, so it stays at 60.

## Editions

The same program plays two ways, set by a file in `profiles\`:

| | `raw` | `recommended` (default) |
|---|---|---|
| Resolution | The PSP's | Three times the PSP's |
| Picture | Hard pixels | Smoothed |
| Songs | About 30 fps | 60 fps |
| Messages about saves | None | Shown |
| Mods | Off | On |
| Language question and English | None | Asked on every start |
| Letters and redrawn pieces | The game's own | Drawn at 4 times the size |

Build and run one with `Tools\build.ps1 -Edition raw`. To change a setting for yourself, put the line in `%LOCALAPPDATA%\ProjectDivaExtendRecomp\settings.ini`, which is read after the edition's file.

The raw edition is as close to the original as this project can make it, not a proven match. Its system dialogs, such as the save slot list, still choose by themselves, as they are shown only in the recommended edition, and its frame rate has not been compared with a real PSP.

## Languages

The game can be played in Japanese, English, German, French, Spanish and Italian. It asks which language to play in each time it starts, between its intros and its title. Put `language_prompt = 0` in `settings.ini` to be asked only when no choice has been saved. Choices are kept beside the saves, in `ms\PSP\SAVEDATA\ULJM05472RECOMP\OPTIONS.INI`, not inside the game's save, whose format stays as a PSP would read it.

The German, French, Spanish and Italian translations were written without native speakers and have not been reviewed by any yet, so expect some awkward or wrong wording. Corrections are welcome in `lang/<code>.txt`, `lang/<code>_images.txt` and `lang/<code>_ui.txt`.

The recommended edition adds rows to the game's own Options window: language, song names and lyrics in romaji (each on its own), whether to ask the language at each start, the confirm button, the button icons (PlayStation, or A and B as on Xbox or Nintendo controllers, where A and B are swapped), and the keyboard and controller buttons, with a second key if wanted. It also adds a background dim for songs, from off to 100%, and [Note timing](#before-you-play-set-note-timing), from -100 to +300 ms. The song names come from `lang\romaji_titles.txt`. The lyrics are never in this repository: `Tools\romaji.py` makes them during the build from your copy of the game, using a dictionary, so a line can come out misread. The language changes at once. These are kept in the same file, and the row that asks wins over `language_prompt`. Put `extras = 0` in `settings.ini` to leave the window as the game has it.

In the Free Play song list, Select sorts the songs (the game's order, by name, by best score, by BPM, or last played first) and L and R change the module worn, between those obtained; on Rin's and Len's songs, between their own and their swimwear. On the modules' screen, Select sorts them (the game's order, by name, obtained first, or last played in first). When each song and module was last played is kept in `PLAYED.INI`, beside the options. The Options row **Rin & Len songs** set to Module has their songs sung in the module worn, as all the others are. In a song, L and R together play it again from the start (the key and buttons for this can be changed in Controls).

The Japanese is never replaced. `lang\en.txt` lists the address of each original text and its English, and the game's words are swapped as they reach the screen. Song names, lyrics and illustrator credits have no lines in it, so they stay as they are. `lang\en_images.txt` does the same for words drawn into pictures: `Tools\lang_images.py` makes those pictures from your copy of the game each time it builds, in a folder outside this repository.

`Tools\lang.py` shows both sides of a translation, and lists what the game has displayed with no translation yet.

This project's own words, in its menus, screens and messages, are in `lang\<code>_ui.txt`, one `key = text` per line in UTF-8, for every language including Japanese. A word missing from a language shows in English. `lang\languages.txt` lists the languages in the order the language screen shows them, with each one's name in itself. To add a language, add its line there and its files: `<code>_ui.txt`, `<code>.txt` for the game's text and `<code>_images.txt` for its pictures. Its flag is drawn in `src\host\language_screen.c`. The game's font has no accented letters, so `lang\letters.txt` lists those the translations use, each drawn over a character the game never shows. A letter missing from that list shows without its accent, or as `?`.

The build draws each language's pictures in a process of its own, as many at once as the computer has processors and free memory for.

## Fonts

`fonts\` holds [M PLUS Rounded 1c](https://fonts.google.com/specimen/M+PLUS+Rounded+1c) under the SIL Open Font License (`fonts\OFL.txt`). `Tools\hd_font.py` redraws the game's letters from it at four times their size. To use another font, put its file in `%LOCALAPPDATA%\ProjectDivaExtendRecomp\fonts`, where it takes priority. Fonts placed there stay on your computer.

## Larger textures

`Tools\hud_vector.py` draws the song screen's HUD and note symbols from vectors, and `Tools\hd_font.py` and `Tools\lang_images.py` redraw letters and translated words from a font, all at four times the size. Every other texture is the game's own, unchanged. Set `hd_textures = 0` to play with the originals everywhere.

To list what is still at the game's own resolution, build with `Tools\build.ps1 -SaveTextures`. Those textures are saved to `%LOCALAPPDATA%\ProjectDivaExtendRecomp\data\texture_cache`, beside the saves. They are the game's pictures, so never share them.

## Mods

A mod is a folder in `%LOCALAPPDATA%\ProjectDivaExtendRecomp\mods`, and every file in it replaces the game's file of the same name. Your game files are never changed, and removing the folder undoes the mod. The `raw` edition ignores them.

```
mods\my mod\title.png                     an entry in an AFS archive
mods\my mod\pv_01_easy.dsc                folders inside a mod are only for tidiness
mods\my mod\disc\PSP_GAME\USRDIR\x.ini    any other file on the disc
```

If two mods replace one file, the later folder in alphabetical order wins. Use `Tools\afs.py` to find and extract files to start from. A replacement must be in the format the game expects, and very large ones may be more than the game has memory for. Never share files extracted from the game.

The folders `mods\notes` and `mods\modules` are not replacements but skins, added as choices of their own.

### Note skins

Each folder in `mods\notes` is a note style, offered in Options > Notes after the game's own, under the folder's name:

```
mods\notes\my skin\circle.png      one note each, centred in a square
mods\notes\my skin\cross.png
mods\notes\my skin\square.png
mods\notes\my skin\triangle.png
mods\notes\my skin\targets.png     optional: the targets, circle top left, triangle top right,
                                   square bottom left, cross bottom right, on a clear ground
```

A picture left out keeps the game's own. `mods\notes\_template` is written by the game with pictures at the size and place it expects, drawn from code, to start from; folders starting with `_` are not offered. Changes show after a restart.

### Module skins

Each folder in `mods\modules` adds looks to Module Convert's list, after the game's modules. Put a character model in it, with its pictures anywhere inside:

```
mods\modules\my look\model.pmx    a skinned character: MMD's PMX or a binary FBX; each model in the folder is one look
mods\modules\my look\skin.ini     optional: base = N, the module it is worn over (0 if left out)
                                  optional: picture = file, or picture <model> = file, its first material's picture
                                  optional: triangles = N, the most it keeps (8000 if left out)
```

The game converts it when it starts, onto Miku's skeleton: its bones are matched to hers by name (as Mixamo, MMD in Japanese, and Blender's rigs name them), it is scaled to her height, and each part is moved and stretched onto her matching bone, so it dances her motions. A model of more triangles than the game's are made simpler, keeping outlines and the pictures' seams, and simpler still if it would not fit in the game's room for a model (about 1 MB). Each material shows its own picture, found by the path the model gives or by name anywhere in the folder (PNG, JPEG, BMP, GIF or TGA), made at most 256 by 256 in 256 colours, larger pictures given more room; materials an MMD model hides until a facial expression shows them are left out. The result is kept in `%LOCALAPPDATA%\ProjectDivaExtendRecomp\modules_cache` and made again only when the model, its pictures or `skin.ini` change. A folder with a single model is named after the folder; with several, each is the folder's name and the model's.

A folder can instead hold `body.igb` (and `head.igb`) already in the game's format, as `Tools\igb.py` reads and writes them.

A look is worn over one of the game's modules, its base, whose motions and everything else it keeps; only the models are its own. Up to 75 fit in the list. Its face does not move yet, and glTF/VRM is still to come.

## Rhythm Game Edit: your music, export and import

**Your own music.** Put your songs in `%LOCALAPPDATA%\ProjectDivaExtendRecomp\data\ms\MUSIC`, the Memory Stick's music folder. They show under "Memory Stick" when choosing a song for an Edit, to preview, play and save with. MP3 works, and so do M4A, AAC, Ogg, Opus, FLAC, WAV and WMA, which show in the list as MP3s of their name.

**Exporting.** In Rhythm Game Edit's list to load or delete from, choose an Edit and press Triangle (E on the keyboard). A zip is written to `Documents\Project DIVA Recomp\Export` with every Edit made with that song, and the song itself if it is your own music. Only share music you have the right to share.

**Importing.** Put a zip in `Documents\Project DIVA Recomp\Import` and open the list to load from. Its Edits go into free slots, its song into the music folder, and the zip is moved to `Import\Imported`.

## Ad Hoc over the local network

Ad Hoc's Send Data and Receive Data work between computers on the same local network, with no PSP wireless:

1. Start the game on both computers and open Ad Hoc on both.
2. The first time, allow `diva.exe` on private networks when Windows asks. If the other computer is never found, check that the network is set as private and that the firewall lets `diva.exe` through.
3. One sends and the other receives, as on the PSP. Others see this computer's name.

An Edit made with your own music needs that song on the computer that receives it too, unless it was sent as an exported zip. To try it on one computer, `Tools\build.ps1 -Second` starts a second copy with its own Memory Stick.

## Tools

| Script | Purpose |
|---|---|
| `Tools/check_file.py` | Prints a file's size, SHA-256 and first bytes |
| `Tools/elf_info.py` | Prints the ELF header, segments and PSP module info |
| `Tools/afs.py` | Lists and extracts the files inside the game's AFS archives |
| `Tools/lang.py` | Shows a translation beside the original, and lists what is still untranslated |
| `Tools/lang_images.py` | Makes translated copies of the game's pictures of text |
| `Tools/hd_font.py` | Redraws the game's bitmap fonts from a font file |
| `Tools/psp_analyze.py` | Lists sections, imports and exports, counts instructions and finds relevant strings |

```
python Tools/psp_analyze.py <path to decrypted ELF> [--json output.json]
```

## Fonts and licenses

The MIT license below covers this project's code. `fonts\` is under its own license, as `fonts\OFL.txt` says.

The build downloads [SDL3](https://www.libsdl.org/), under the zlib license, from its official release and checks its hash. It reads controllers other than Xbox ones.

The build also downloads [FFmpeg](https://ffmpeg.org/)'s decoders, under the LGPL 2.1 or later, in a build from [BtbN/FFmpeg-Builds](https://github.com/BtbN/FFmpeg-Builds) made with only LGPL parts, and checks its hash. It keeps `avcodec`, `avutil`, `swresample` and `avformat` with FFmpeg's headers and licence in `%LOCALAPPDATA%\ProjectDivaExtendRecomp`, and copies the four DLLs beside the game, which loads them while it runs to play the opening movie and the music on the Memory Stick. They are not changed and can be replaced by any build of the same version. Without them the movie is skipped and that music stays silent.

## Legal notice and trademarks

This is an unofficial fan project, made for preservation and personal use. It is not affiliated with, endorsed by or sponsored by any of the companies named here, and it is not an official product of theirs.

*Hatsune Miku: Project DIVA* is © SEGA. Hatsune Miku, Kagamine Rin, Kagamine Len, Megurine Luka, MEIKO and KAITO are characters of Crypton Future Media, INC., and Hatsune Miku is © Crypton Future Media, INC., www.piapro.net. SEGA and the SEGA logo are registered trademarks or trademarks of SEGA Corporation or its affiliates. Crypton Future Media and piapro are trademarks of Crypton Future Media, INC. The songs, their lyrics and their videos belong to their creators.

PlayStation and PSP are registered trademarks or trademarks of Sony Interactive Entertainment Inc. Xbox is a trademark of the Microsoft group of companies. Nintendo is a trademark of Nintendo. CRIWARE is a trademark of CRI Middleware Co., Ltd. Discord is a trademark of Discord Inc. All other trademarks belong to their respective owners. They are named only to say what the game, its controllers and its tools are, not to suggest any connection.

No part of the game is in this repository: no executable, no code generated from it, no pictures, sound, video, text or fonts. Everything the project shows of the game is made on your computer, at build time, from a copy you legally own and dumped yourself. Do not share the files the build makes from your copy, and do not ask for or offer copies of the game.

If you hold rights in anything here and believe something should not be, please [open an issue](https://github.com/Rhalekey/ProjectDivaRecomp/issues) and it will be dealt with promptly.

## License

The code in this repository is under the [MIT License](LICENSE). It does not cover the game or its assets, which belong to their respective owners. The `lang\` tables are unofficial fan translations.
