<#
    Ask Claude for help on a hard debugging question without giving it a shell.

    Claude only talks. This script is the bridge: it sends Claude a written
    question plus the exact lines of files we choose, and whenever Claude asks
    for more evidence with a line like

        EVIDENCE: build/game/generated/diva_funcs_195.c 3928-3950

    this script reads those lines from disk and sends them back. Reading files
    costs nothing here, so Claude pays for thinking only, not for paging through
    a 165,000-function codebase. Claude ends its turn with DONE: when it wants
    a reply, or when it is finished.

    Usage (the script file must be run through -File, because script execution
    is otherwise disabled on this machine):

        powershell -NoProfile -ExecutionPolicy Bypass -File Tools\claude_consult.ps1 `
            -PromptFile build\claude_prompt.txt `
            -ContextSpec 'third_party/psprecomp/include/psprecomp/recomp_rt.h:180-220' `
            -OutFile build\logs\claude_jump.txt -MaxTurns 6

    The key comes from the user's environment (HKCU\Environment\ANTHROPIC_API_KEY,
    saved by the installer as Anthropic-API_KEY). Nothing is written to the
    repository except the transcript under build\, which is not committed.
#>
param(
    [Parameter(Mandatory = $true)][string]$PromptFile,
    [string]$OutFile = 'build\logs\claude_consult.txt',
    [string]$ContextSpec = '',
    [string]$Repo = 'C:\ProjectDiva\ProjectDivaExtendRecomp',
    [string]$Model = 'claude-sonnet-5-5',
    [int]$MaxTurns = 6,
    [int]$MaxTokens = 8000
)

$ErrorActionPreference = 'Stop'
$Key = (Get-ItemProperty -Path 'HKCU:\Environment' -Name ANTHROPIC_API_KEY).ANTHROPIC_API_KEY
if (-not $Key) { throw 'No Anthropic key in HKCU\Environment.' }

# The rules Claude has to play by, sent with every request so they cannot be
# forgotten as the transcript grows.
$System = @"
You are helping debug a static recompile of a PSP game into C. You have no
shell and no file access: you see only the excerpts this script sends you, and
you can ask for more with one line per excerpt:
  EVIDENCE: <path relative to the repo root> <firstLine>-<lastLine>
Ask at most six excerpts per turn, and prefer asking over guessing. Keep each
reply under 600 words: hypotheses ranked, the one next experiment, and the
evidence you need. Do not propose changes that need a full rebuild until the
cheap read-only experiments are exhausted. When you want a reply from the
engineer, or you are finished, end the reply with a line that is exactly
DONE: followed by your conclusion.
"@

function Send-Claude([string]$SystemText, $History) {
    $payload = [ordered]@{
        model      = $Model
        max_tokens = $MaxTokens
        system     = $SystemText
        messages   = $History
    }
    $json = $payload | ConvertTo-Json -Depth 12 -Compress
    $tmp = Join-Path $env:TEMP ('claude_payload_' + [guid]::NewGuid().ToString('N') + '.json')
    [System.IO.File]::WriteAllText($tmp, $json, (New-Object System.Text.UTF8Encoding($false)))
    try {
        $raw = & curl.exe -s -X POST 'https://api.anthropic.com/v1/messages' `
            -H "x-api-key: $Key" -H 'anthropic-version: 2023-06-01' `
            -H 'content-type: application/json' --data-binary "@$tmp"
        if ($LASTEXITCODE -ne 0) { throw "curl failed with exit code $LASTEXITCODE" }
    } finally {
        Remove-Item $tmp -ErrorAction SilentlyContinue
    }
    $obj = $raw | ConvertFrom-Json
    if ($obj.type -eq 'error') { throw "Anthropic error: $($obj.error.type) - $($obj.error.message)" }
    $text = (($obj.content | Where-Object { $_.type -eq 'thinking' } |
              ForEach-Object { '[thinking] ' + $_.thinking }) +
             ($obj.content | Where-Object { $_.type -eq 'text' } |
              ForEach-Object { $_.text })) -join "`n"
    return [pscustomobject]@{
        text       = $text
        in         = [int]$obj.usage.input_tokens
        out        = [int]$obj.usage.output_tokens
        stop       = $obj.stop_reason
    }
}

# Turn one excerpt: "path:start-end" lines we hand over unasked, because the
# engineer already knows they matter. Lines are prefixed with their number so
# Claude can cite them back precisely.
function Read-Slice([string]$Spec) {
    $path, $range = $Spec -split ':', 2
    if (-not $range) { $range = '1-200' }
    $first, $last = $range -split '-', 2
    if (-not $last) { $last = $first }
    $full = if ($path -match '^[A-Za-z]:\\') { $path } else { Join-Path $Repo $path }
    if (-not (Test-Path -LiteralPath $full)) { return "$path (does not exist)`n" }
    $lines = @(Get-Content -LiteralPath $full)
    $sb = New-Object System.Text.StringBuilder
    [void]$sb.AppendLine("=== $path lines $first-$last (file has $($lines.Count) lines) ===")
    for ($i = [Math]::Max(1, [int]$first); $i -le [Math]::Min([int]$last, [Math]::Min($lines.Count, [int]$first + 200)); $i++) {
        [void]$sb.AppendLine(('{0,6}: {1}' -f $i, $lines[$i - 1]))
    }
    return $sb.ToString()
}

$prompt = Get-Content -LiteralPath $PromptFile -Raw
$context = ''
foreach ($spec in ($ContextSpec -split ';')) { if ($spec.Trim()) { $context += Read-Slice $spec } }

$dir = Split-Path -LiteralPath $OutFile
if ($dir) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
Set-Content -LiteralPath $OutFile -Value "Claude consult, model $Model, started $(Get-Date -Format 's')`n"

$history = @()
$totalIn = 0
$totalOut = 0
for ($turn = 1; $turn -le $MaxTurns; $turn++) {
    $ask = $prompt
    if ($turn -eq 1) { $ask = $context + "`n" + $prompt }
    $history += @{ role = 'user'; content = $ask }
    Add-Content -LiteralPath $OutFile -Value "`n--- engineer turn $turn ---`n$ask"
    $reply = Send-Claude $System $history
    $totalIn += $reply.in
    $totalOut += $reply.out
    Add-Content -LiteralPath $OutFile -Value "`n--- claude turn $turn (in $($reply.in) / out $($reply.out) tokens, stop $($reply.stop)) ---`n$($reply.text)"
    Write-Host "turn $turn`: claude used $($reply.in) input / $($reply.out) output tokens"

    # Feed back what Claude asked for, reading the files here at zero cost.
    $asks = [regex]::Matches($reply.text, '(?m)^EVIDENCE:\s*(\S+)\s+(\d+-\d+)\s*$') |
        Select-Object -First 6
    $replyText = $reply.text -replace '(?m)^EVIDENCE:.*$', '[evidence requested below]'
    $next = $replyText.TrimEnd()
    foreach ($m in $asks) {
        $next += "`n" + (Read-Slice ($m.Groups[1].Value + ':' + $m.Groups[2].Value))
    }
    $history += @{ role = 'assistant'; content = $next }
    $ask = ''
    if ($reply.text -match '(?m)^DONE:') { break }
    if (-not $asks) {
        $ask = 'No further evidence was requested. Reply again with your ranked hypotheses, the single next experiment, and DONE:.'
    }
}
Add-Content -LiteralPath $OutFile -Value "`nTotal Claude tokens: $totalIn in / $totalOut out`nTranscript: $OutFile"
Write-Host "consult finished: $totalIn input / $totalOut output tokens, transcript at $OutFile"
