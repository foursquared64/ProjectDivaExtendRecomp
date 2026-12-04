# Builds the recompilation from your own game dump, then runs it for a while.
#
#   powershell -ExecutionPolicy Bypass -File Tools\build.ps1 [-Game <dir>] [-Edition raw|recommended] [-Seconds <n>] [-SkipTests] [-SaveTextures] [-Player] [-Second]
#
# -Second also starts a second copy of the game, to try ad hoc play on one computer: its saves are a
# copy of the main save and options only (no Edits, no music), in %LOCALAPPDATA%\ProjectDivaExtendRecomp\data2,
# and its log is build\logs\run2.txt.
#
# -Player ignores the test switches in dev.ini, as Play.bat does. They are in src\host\settings.c.
#
# -Game is the folder holding PSP_GAME; its SYSDIR needs NPJH50465_EBOOT.BIN, the
# decrypted executable dumped with PPSSPP. The compiler is installed once into
# %LOCALAPPDATA%\ProjectDivaExtendRecomp, not system-wide. Output and logs go to build\.

param(
    [string]$Game = "",
    [string]$Edition = "recommended",
    [switch]$SaveTextures,
    [switch]$BuildOnly,
    [switch]$Player,
    [int]$Seconds = 60,
    [switch]$SkipTests,
    [switch]$Second
)

$Root = Split-Path -Parent $PSScriptRoot
if (-not $Game) {
    $Game = (Get-ChildItem $Root -Directory | Where-Object { Test-Path (Join-Path $_.FullName "PSP_GAME") } | Select-Object -First 1).FullName
}
$Elf = Join-Path $Game "PSP_GAME\SYSDIR\NPJH50465_EBOOT.BIN"
if (-not (Test-Path $Elf)) { Write-Host "Could not find $Elf. See INSTALL.md."; exit 1 }

# Everything this project knows about the game's code and files is for this one version.
# This is the decrypted EBOOT PPSSPP dumps when it boots this ISO. The ISO's UPDATE files are zeroed
# placeholders and the 1.01 patch really sits inside DATA1.DNS, so this original EBOOT is the base
# module the ISO boots; the patch lands in memory at run time. Re-check hook addresses against what
# the game actually runs.
$ExpectedElf = "394E93E083B014BB547EB4FA6200CAB36E532BD4"
if ((Get-FileHash $Elf -Algorithm SHA1).Hash -ne $ExpectedElf) {
    Write-Host "This executable is not NPJH50465 v1.01, or it was not extracted decrypted."
    Write-Host "Expected SHA-1 $ExpectedElf. See INSTALL.md."
    exit 1
}

$EditionFile = Join-Path $Root "profiles\$Edition.ini"
if (-not (Test-Path $EditionFile)) { Write-Host "Unknown edition: $Edition"; exit 1 }

$Build = Join-Path $Root "build"
$Logs = Join-Path $Build "logs"
New-Item -ItemType Directory -Force $Logs | Out-Null
$Log = Join-Path $Logs "build.txt"
$RunLog = Join-Path $Logs "run.txt"
Remove-Item $Log, $RunLog -ErrorAction SilentlyContinue

function Step($name) {
    Write-Host "== $name"
    "== $name  $(Get-Date -Format HH:mm:ss)" *>> $Log
}
# What a step made is good while what it was made from is the same, as its stamp says.
function Is-Stale($stamp, $wanted) {
    return -not (Test-Path $stamp) -or (Get-Content $stamp) -ne $wanted
}
# Someone may attach the logs to a public issue, so their home folder, which has their user name
# in it, is not spelled out. A failure here only leaves the logs as they were.
function Hide-UserFolder {
    if (-not $env:USERPROFILE -or $env:USERPROFILE.Length -lt 4) { return }
    $Back = [regex]::Escape($env:USERPROFILE)
    $Forward = [regex]::Escape($env:USERPROFILE.Replace('\', '/'))
    foreach ($File in @($Log, $RunLog)) {
        if (-not (Test-Path $File)) { continue }
        try {
            $Text = Get-Content -Raw $File -ErrorAction Stop
            if ($Text) { ($Text -replace $Back, '%USERPROFILE%' -replace $Forward, '%USERPROFILE%') | Set-Content -NoNewline -Encoding Unicode $File -ErrorAction Stop }
        } catch {}
    }
}
function Fail($name) {
    Get-Job | Remove-Job -Force -ErrorAction SilentlyContinue
    "FAILED: $name" *>> $Log
    Write-Host "FAILED: $name (see $Log)"
    "FIM" *>> $Log
    Hide-UserFolder
    exit 1
}

# ---- toolchain: a path without spaces, because cmd has to run these wrappers
$Tc = Join-Path $env:LOCALAPPDATA "ProjectDivaExtendRecomp\toolchain"
$Py = Join-Path $Tc "Scripts\python.exe"
if (-not (Test-Path (Join-Path $Tc "Scripts\zcc.cmd"))) {
    Step "installing the compiler"
    python -m venv $Tc *>> $Log
    & $Py -m pip install -q cmake ninja ziglang *>> $Log
    if ($LASTEXITCODE -ne 0) { Fail "install the compiler" }
    foreach ($pair in @(@("cc", "zcc"), @("ar", "zar"), @("ranlib", "zranlib"))) {
        "@`"$Py`" -m ziglang $($pair[0]) %*" | Set-Content -Encoding ascii (Join-Path $Tc "Scripts\$($pair[1]).cmd")
    }
}
$env:PATH = "$(Join-Path $Tc 'Scripts');$env:PATH"
$Tools = @(
    "-DCMAKE_C_COMPILER=$(Join-Path $Tc 'Scripts\zcc.cmd')",
    "-DCMAKE_AR=$(Join-Path $Tc 'Scripts\zar.cmd')",
    "-DCMAKE_RANLIB=$(Join-Path $Tc 'Scripts\zranlib.cmd')"
)

# ---- what is downloaded: started now, each in a job of its own, so that it comes in while the
# recompiler and the game compile, and waited for only where it is used. Each job leaves its folder
# whole or not at all; a failure is reported where it is waited for.
$FfVersion = "n8.1.3-9-g29e619e767"
$FfName = "ffmpeg-$FfVersion-win64-lgpl-shared-8.1"
$FfHash = "3E47BDA1607740550141E37C0E49D1E5182B34699F15ADFD137EE266D346811A"
$FfDir = Join-Path $env:LOCALAPPDATA "ProjectDivaExtendRecomp\$FfName"
$FfDlls = @("avcodec-62.dll", "avutil-60.dll", "swresample-6.dll", "avformat-62.dll")
$SdlVersion = "3.4.18"
$SdlHash = "75C2C0FC74E7D1206AAEDC22893A35887332F4F85F5C8B74FDDC10D177985F2C"
$SdlDir = Join-Path $env:LOCALAPPDATA "ProjectDivaExtendRecomp\SDL3-$SdlVersion"
$SdlDll = Join-Path $SdlDir "SDL3.dll"
$FfJob = $null
if (-not (Test-Path (Join-Path $FfDir "include\libavcodec\avcodec.h")) -or -not (Test-Path (Join-Path $FfDir "bin\avformat-62.dll"))) {
    Step "downloading FFmpeg $FfVersion (for the movies), meanwhile"
    $FfJob = Start-Job -ArgumentList $FfName, $FfHash, $FfDir, $FfDlls, (Join-Path $Build "$FfName.zip") -ScriptBlock {
        param($FfName, $FfHash, $FfDir, $FfDlls, $FfZip)
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        $ProgressPreference = "SilentlyContinue"
        try {
            Invoke-WebRequest -UseBasicParsing -OutFile $FfZip "https://github.com/BtbN/FFmpeg-Builds/releases/download/autobuild-2026-09-30-13-08/$FfName.zip" -ErrorAction Stop
            if ((Get-FileHash $FfZip -Algorithm SHA256).Hash -ne $FfHash) { throw "the downloaded file does not match its hash" }
            Add-Type -AssemblyName System.IO.Compression.FileSystem
            $zip = [IO.Compression.ZipFile]::OpenRead($FfZip)
            try {
                foreach ($entry in $zip.Entries) {
                    $inner = $entry.FullName.Substring($entry.FullName.IndexOf("/") + 1)
                    $keep = $inner -like "include/*" -or $inner -eq "LICENSE.txt" -or ($FfDlls | Where-Object { $inner -eq "bin/$_" })
                    if (-not $keep -or $entry.Name -eq "") { continue }
                    $target = Join-Path $FfDir ($inner -replace "/", "\")
                    New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
                    [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $target, $true)
                }
            } finally { $zip.Dispose() }
            "ok"
        } catch { "$_" } finally { Remove-Item $FfZip -ErrorAction SilentlyContinue }
    }
}
$SdlJob = $null
if (-not (Test-Path $SdlDll)) {
    $SdlJob = Start-Job -ArgumentList $SdlVersion, $SdlHash, $SdlDir, (Join-Path $Build "SDL3-$SdlVersion.zip") -ScriptBlock {
        param($SdlVersion, $SdlHash, $SdlDir, $SdlZip)
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        $ProgressPreference = "SilentlyContinue"
        try {
            Invoke-WebRequest -UseBasicParsing -OutFile $SdlZip "https://github.com/libsdl-org/SDL/releases/download/release-$SdlVersion/SDL3-$SdlVersion-win32-x64.zip" -ErrorAction Stop
            if ((Get-FileHash $SdlZip -Algorithm SHA256).Hash -ne $SdlHash) { throw "the downloaded file does not match its hash" }
            Expand-Archive -Force $SdlZip $SdlDir -ErrorAction Stop
            "ok"
        } catch { "$_" } finally { Remove-Item $SdlZip -ErrorAction SilentlyContinue }
    }
}
# The dictionary the romaji is made with, into the compiler's Python, unless it is there.
$RomajiJob = $null
& $Py -c "import fugashi, unidic_lite" *> $null
if ($LASTEXITCODE -ne 0) {
    $RomajiJob = Start-Job -ArgumentList $Py -ScriptBlock {
        param($Py)
        & $Py -m pip install -q fugashi==1.5.2 unidic-lite==1.0.8 2>&1 | Out-String
    }
}
# What a job said, once it is done: "ok", or why it failed.
function Wait-Download($job) {
    if (-not $job) { return "ok" }
    $said = (Receive-Job -Wait -AutoRemoveJob $job | Out-String).Trim()
    return $said
}

# ---- the toolkit's own tests
if (-not $SkipTests) {
    Step "the recompiler's tests"
    $Tests = Join-Path $Build "tests"
    cmake -S (Join-Path $Root "third_party\psprecomp") -B $Tests -G Ninja -DCMAKE_BUILD_TYPE=Release @Tools -DPSPRECOMP_REAL_THREADS=ON *>> $Log
    cmake --build $Tests *>> $Log
    if ($LASTEXITCODE -ne 0) { Fail "compile the tests" }
    # Tests that passed pass again until one of them is built anew.
    $Passed = Join-Path $Tests "passed.txt"
    $Newest = (Get-ChildItem $Tests -Recurse -Filter *.exe | Measure-Object LastWriteTime -Maximum).Maximum
    if (-not (Test-Path $Passed) -or (Get-Item $Passed).LastWriteTime -lt $Newest) {
        Remove-Item $Passed -ErrorAction SilentlyContinue
        ctest --test-dir $Tests --output-on-failure *>> $Log
        if ($LASTEXITCODE -ne 0) { Fail "tests" }
        Get-Date | Set-Content $Passed
    }
}

# ---- recompile, then build the game against what came out
$Out = Join-Path $Build "game"
$Gen = Join-Path $Out "generated"
Step "compiling the recompiler"
cmake -S $Root -B $Out -G Ninja -DCMAKE_BUILD_TYPE=Release @Tools *>> $Log
cmake --build $Out --target allegrexrecomp *>> $Log
if ($LASTEXITCODE -ne 0) { Fail "compile the recompiler" }

Step "generating C from the game"
New-Item -ItemType Directory -Force $Gen | Out-Null
$Recomp = Join-Path $Out "third_party\psprecomp\tools\allegrexrecomp\allegrexrecomp.exe"
# TODO (next task): these addresses belonged to Project DIVA 1. None have been found again in this
# game's code yet, so the list is empty: the generated code calls no host hook and the game boots as
# itself (raw edition). The hook functions in hooks.c, controls.c, timing.c, song_sort.c,
# module_sort.c and practice.c will each get a new address once Claude relocates them against this
# EBOOT and confirms them at run time in PPSSPP.
$Hooks = @()
$GenStamp = Join-Path $Out "generated_from.txt"
$GenWanted = "$ExpectedElf $((Get-FileHash $Recomp).Hash) $($Hooks -join ' ')"
if ((Is-Stale $GenStamp $GenWanted) -or -not (Test-Path (Join-Path $Gen "diva_register.c"))) {
    Remove-Item $GenStamp -ErrorAction SilentlyContinue
    # The recompiler writes a different number of units for every game, and the build compiles
    # whatever CMake found in this folder. A unit left over from the previous game is compiled as
    # if it were current: switching from Project DIVA 1 left 1,153 units where this game writes
    # 428, and the stale ones called functions this module does not have. Clear the folder, so a
    # regeneration cannot be judged against the last game's code.
    if (Test-Path $Gen) { Get-ChildItem $Gen -File | Remove-Item -Force }
    & $Recomp funcs $Elf *>> $Log
    & $Recomp emit $Elf $Gen diva ($Hooks | ForEach-Object { "--hook"; $_ }) *>> $Log
    if ($LASTEXITCODE -ne 0) { Fail "generate C" }
    & $Recomp funcs $Elf --list *> (Join-Path $Logs "funcs.txt")
    $GenWanted | Set-Content $GenStamp
}

# ---- FFmpeg, for the movies and the Memory Stick's music: its LGPL decoders and reader, loaded by
# the game at run time. Only the headers it is compiled with, the DLLs it loads and the licence are
# kept. The game runs without it, so a failure here only costs the movies and the music. The hash is
# the one the build's release publishes. Downloaded meanwhile (above).
$said = Wait-Download $FfJob
if ($said -ne "ok") {
    "FFmpeg not installed: $said" *>> $Log
    Write-Host "Warning: could not download FFmpeg ($said). The opening movie will be skipped."
}
$FfInclude = Join-Path $FfDir "include"
$FfArgs = @()
if (Test-Path (Join-Path $FfInclude "libavcodec\avcodec.h")) {
    $FfArgs = @("-DPSPRECOMP_FFMPEG_INCLUDE=$($FfInclude -replace '\\', '/')")
    foreach ($dll in $FfDlls) {
        $from = Join-Path $FfDir "bin\$dll"
        if (Test-Path $from) { Copy-Item -Force $from $Out }
    }
} else {
    $FfArgs = @("-DPSPRECOMP_FFMPEG_INCLUDE=")
}

Step "compiling the game (this can take a long time)"
$sw = [Diagnostics.Stopwatch]::StartNew()
cmake -S $Root -B $Out @FfArgs *>> $Log
cmake --build $Out --target diva -- -k 0 *>> $Log
$built = $LASTEXITCODE
"compile time: $([math]::Round($sw.Elapsed.TotalMinutes,1)) min" *>> $Log
if ($built -ne 0) { Fail "compile the game" }

# ---- SDL3, for controllers other than Xbox ones. The game runs without it, so a failure here
# only costs those controllers. The hash is the one the official release publishes. Downloaded
# meanwhile (above).
$said = Wait-Download $SdlJob
if ($said -ne "ok") {
    "SDL not installed: $said" *>> $Log
    Write-Host "Warning: could not download SDL ($said). Only Xbox controllers will work."
}
if (Test-Path $SdlDll) { Copy-Item -Force $SdlDll $Out }

$HdDir = Join-Path $env:LOCALAPPDATA "ProjectDivaExtendRecomp\textures_hd"
New-Item -ItemType Directory -Force $HdDir | Out-Null

if (-not $BuildOnly) {
# The HUD, the font and the pictures with words all read the game's own art out of
# media\afs\DivaDataList.afs. Not every game keeps its art there -- an Extend build
# carries it in CRI archives instead -- so when the file is absent these three
# simply do not run, and the game still works with its own art.
$Archive = Join-Path $Game "PSP_GAME\USRDIR\media\afs\DivaDataList.afs"
$HaveArchive = Test-Path $Archive
if (-not $HaveArchive) {
    Write-Host "Note: $Archive is not in this game, so its HUD, font and word pictures are left as the game made them."
}

# ---- the song screen's HUD, drawn from vectors. Made again when the drawing changes.
$HudTool = Join-Path $Root "Tools\hud_vector.py"
$HudStamp = Join-Path $HdDir "hud_made_from.txt"
$HudWanted = (Get-FileHash $HudTool).Hash
if ($HaveArchive -and (Is-Stale $HudStamp $HudWanted)) {
    Step "drawing the HUD"
    python $HudTool $Game $HdDir *>> $Log
    if ($LASTEXITCODE -ne 0) { Fail "draw the HUD" }
    $HudWanted | Set-Content $HudStamp
}

# ---- the hit effects, drawn from code. Made again when the drawing changes.
$FxTool = Join-Path $Root "Tools\fx_vector.py"
$FxStamp = Join-Path $HdDir "fx_made_from.txt"
$FxWanted = (Get-FileHash $FxTool).Hash
if (Is-Stale $FxStamp $FxWanted) {
    Step "drawing the hit effects"
    python $FxTool $HdDir *>> $Log
    if ($LASTEXITCODE -ne 0) { Fail "draw the hit effects" }
    $FxWanted | Set-Content $FxStamp
}

# ---- the languages, from lang\languages.txt, each with a table of the words in its pictures. Japanese
# is the game's own: its pictures with words are left as they are, and only the menus' pieces drawn.
$LangDir = Join-Path $Root "lang"
$Languages = @(Get-Content (Join-Path $LangDir "languages.txt") -Encoding UTF8 |
    Where-Object { $_ -and -not $_.StartsWith('#') } | ForEach-Object { ($_ -split '\|')[0].Trim() } |
    Where-Object { Test-Path (Join-Path $LangDir "$($_)_images.txt") })
$LettersHash = (Get-FileHash (Join-Path $LangDir "letters.txt")).Hash

# ---- text from a font of the player's own if one is in the folder, or else from the free
# one this project carries. Made once for each font.
$FontDir = Join-Path $env:LOCALAPPDATA "ProjectDivaExtendRecomp\fonts"
New-Item -ItemType Directory -Force $FontDir | Out-Null
$FontFile = Get-ChildItem $FontDir -File | Where-Object { $_.Extension -match '^\.(ttf|ttc|otf)$' } | Select-Object -First 1
if (-not $FontFile) { $FontFile = Get-Item (Join-Path $Root "fonts\MPLUSRounded1c-Medium.ttf") }
if ($HaveArchive -and $FontFile) {
    $Stamp = Join-Path $HdDir "font_made_from.txt"
    # The number changes when what the tool writes does; the letters it draws are lang\letters.txt.
    $Made = "$($FontFile.Name) 5 $LettersHash"
    if (Is-Stale $Stamp $Made) {
        Step "drawing the font $($FontFile.Name) (takes a few minutes, only the first time)"
        python (Join-Path $Root "Tools\hd_font.py") $Game $FontFile.FullName $HdDir *>> $Log
        if ($LASTEXITCODE -ne 0) { Fail "draw the font" }
        $Made | Set-Content $Stamp
    }
}

# ---- pictures with words in them, made from the game's own, for each language, and the menus'
# common pieces from vectors. These use the font as well, so they are made again when it or the words
# change. The large versions of the first go in the language's own folder, which the game looks in
# first: the shared one would hold whichever language was made last, and show it in the others.
#
# Each language takes minutes, and they do not depend on one another, so several are made at once:
# as many as this computer has processors, and its free memory has room for at $PerLanguageMB each.
# One processor makes them one at a time, as before.
$PerLanguageMB = 400   # measured: about 150 MB at most for each tool
$LangTool = Join-Path $Root "Tools\lang_images.py"
$UiTool = Join-Path $Root "Tools\ui_vector.py"
$Work = @()
if (-not $HaveArchive) { Write-Host "Note: this game has no $($Archive | Split-Path -Leaf), so the pictures with words in them and the menu pieces are left as the game made them." }
if ($HaveArchive) {
foreach ($Language in $Languages) {
    $LangTable = Join-Path $LangDir "$($Language)_images.txt"
    $UiWords = Join-Path $LangDir "$($Language)_ui.txt"
    # Only the words drawn into pictures count: the names of languages added elsewhere do not.
    $PictureWords = (Get-Content $UiWords -Encoding UTF8 | Where-Object { $_.StartsWith("pictures.") }) -join "|"
    $PictureWords = [BitConverter]::ToString([Security.Cryptography.SHA1]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($PictureWords))).Replace("-", "")
    $Item = [ordered]@{ Language = $Language }
    $Item.PicturesStamp = Join-Path $HdDir "pictures_$($Language)_made_from.txt"
    $Item.PicturesWanted = "$($FontFile.Name) $((Get-FileHash $LangTable).Hash) $((Get-FileHash $LangTool).Hash) $LettersHash large in lang"
    $Item.VectorsStamp = Join-Path $HdDir "vector_$($Language)_made_from.txt"
    $Item.VectorsWanted = "$($FontFile.Name) $((Get-FileHash $LangTable).Hash) $((Get-FileHash $UiTool).Hash) $((Get-FileHash $HudTool).Hash) $((Get-FileHash $LangTool).Hash) $LettersHash $PictureWords"
    $Item.Pictures = if ($Language -ne "ja" -and (Is-Stale $Item.PicturesStamp $Item.PicturesWanted)) { "1" } else { "0" }
    $Item.Vectors = if (Is-Stale $Item.VectorsStamp $Item.VectorsWanted) { "1" } else { "0" }
    if ($Item.Pictures -eq "1" -or $Item.Vectors -eq "1") { $Work += [pscustomobject]$Item }
}
if ($Work.Count) {
    $FreeMB = [int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1024)
    $AtOnce = [Math]::Min([Math]::Min($Work.Count, [Environment]::ProcessorCount), [Math]::Floor($FreeMB / $PerLanguageMB))
    if ($AtOnce -lt 1) { $AtOnce = 1 }
    Step "drawing the pictures of $($Work.Count) language(s), $AtOnce at a time ($([Environment]::ProcessorCount) processors, $FreeMB MB free)"
    $Worker = Join-Path $Root "Tools\lang_pictures.ps1"
    $Running = @()
    foreach ($Item in $Work) {
        while (@($Running | Where-Object { -not $_.Process.HasExited }).Count -ge $AtOnce) { Start-Sleep -Milliseconds 500 }
        $ItemLog = Join-Path $Logs "pictures_$($Item.Language).txt"
        Remove-Item $ItemLog -ErrorAction SilentlyContinue
        $Arguments = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$Worker`"", "-Root", "`"$Root`"", "-Game", "`"$Game`"",
            "-Font", "`"$($FontFile.FullName)`"", "-Language", $Item.Language, "-Log", "`"$ItemLog`"",
            "-Pictures", $Item.Pictures, "-PicturesStamp", "`"$($Item.PicturesStamp)`"", "-PicturesWanted", "`"$($Item.PicturesWanted)`"",
            "-Vectors", $Item.Vectors, "-VectorsStamp", "`"$($Item.VectorsStamp)`"", "-VectorsWanted", "`"$($Item.VectorsWanted)`"")
        $Process = Start-Process powershell -ArgumentList $Arguments -PassThru -WindowStyle Hidden
        $null = $Process.Handle   # so that its exit code can be read once it ends
        $Running += [pscustomobject]@{ Language = $Item.Language; Process = $Process; Log = $ItemLog }
    }
    $Failed = @()
    foreach ($Job in $Running) {
        $Job.Process.WaitForExit()
        if (Test-Path $Job.Log) { Get-Content $Job.Log *>> $Log }
        if ($Job.Process.ExitCode -ne 0) { $Failed += $Job.Language }
    }
    if ($Failed.Count) { Fail "draw the pictures of $($Failed -join ', ')" }
}
}   # only when the game carries the archive these tools read

# ---- song names and lyrics in romaji, made here from this copy of the game. The game runs
# without them, so a failure only costs the romaji, and the next build tries again.
$RomajiTool = Join-Path $Root "Tools\romaji.py"
$RomajiTitles = Join-Path $Root "lang\romaji_titles.txt"
$RomajiStamp = Join-Path $HdDir "romaji_made_from.txt"
$RomajiWanted = "$((Get-FileHash $RomajiTool).Hash) $((Get-FileHash $RomajiTitles).Hash)"
if (Is-Stale $RomajiStamp $RomajiWanted) {
    Step "generating romaji for song names and lyrics"
    (Wait-Download $RomajiJob) *>> $Log
    $RomajiJob = $null
    & $Py $RomajiTool $Elf $RomajiTitles (Join-Path $env:LOCALAPPDATA "ProjectDivaExtendRecomp\lang\romaji") *>> $Log
    if ($LASTEXITCODE -eq 0) { $RomajiWanted | Set-Content $RomajiStamp }
    else { Write-Host "Warning: the lyrics could not be converted to romaji. Song names may still be available. See $Log." }
}

# A download nothing waited for yet (the romaji's, when the romaji was already made) ends before this does.
if ($RomajiJob) { (Wait-Download $RomajiJob) *>> $Log }
}   # artwork steps: a full build draws them; -BuildOnly stops after the compile

if ($BuildOnly) { "FIM" *>> $Log; Hide-UserFolder; exit 0 }

# ---- run
Step "running the game for $Seconds seconds"
$env:DIVA_PROFILE = $EditionFile
$env:DIVA_LANG_DIR = Join-Path $Root "lang"
if ($Player) { $env:DIVA_NO_DEV = "1" }
if ($SaveTextures) { $env:DIVA_SAVE_TEXTURES = "1" } else { Remove-Item Env:DIVA_SAVE_TEXTURES -ErrorAction SilentlyContinue }
# Saves live outside build\, so that cleaning a build never loses them.
$Data = Join-Path $env:LOCALAPPDATA "ProjectDivaExtendRecomp\data"
$Exe = Join-Path $Out "diva.exe"
if ($Second) {
    # The second copy's own Memory Stick: the main save and the options, nothing else.
    $Data2 = Join-Path $env:LOCALAPPDATA "ProjectDivaExtendRecomp\data2"
    $Saves2 = Join-Path $Data2 "ms\PSP\SAVEDATA"
    New-Item -ItemType Directory -Force $Saves2 | Out-Null
    foreach ($Folder in "NPJH50465MAIN00", "NPJH50465RECOMP") {
        $From = Join-Path $Data "ms\PSP\SAVEDATA\$Folder"
        if ((Test-Path $From) -and -not (Test-Path (Join-Path $Saves2 $Folder))) { Copy-Item -Recurse $From $Saves2 }
    }
    $env:DIVA_NICKNAME = "Second copy"
    Start-Process -FilePath $Exe -ArgumentList "`"$Elf`"", "`"$Game`"", "`"$Data2`"", $Seconds -RedirectStandardError (Join-Path $Logs "run2.txt") -RedirectStandardOutput (Join-Path $Logs "run2_out.txt")
    Remove-Item Env:DIVA_NICKNAME
}
& $Exe $Elf $Game $Data $Seconds *> $RunLog
"game exit code: $LASTEXITCODE" *>> $Log
"FIM" *>> $Log
Hide-UserFolder
Write-Host "Done. Logs are in $Logs"
