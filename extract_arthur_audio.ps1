param(
    [string]$Rdr2Dir = "C:\Games\Red Dead Redemption 2",
    [string]$ToolsDir = ""
)
$ErrorActionPreference = "Stop"

$scriptRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$toolsDir = if ($ToolsDir) { $ToolsDir } elseif ($env:RDR2_TOOLS_DIR) { $env:RDR2_TOOLS_DIR } else { Join-Path $scriptRoot "tools\rdr2_tools" }
$binDir   = Join-Path $toolsDir "Swage\build\src\explorer\Release"
$vgm      = Join-Path $toolsDir "vgmstream\vgmstream-cli.exe"
$rawOut   = Join-Path $toolsDir "extracted"
$shadesAudio = Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) "..\ScriptHookVI_v1.0_Public_Release\scripts\ShadesAudio"

if (-not (Test-Path (Join-Path $binDir "rdr2_extract.exe"))) {
    throw "rdr2_extract.exe missing at $binDir"
}

$sfxDir = Join-Path $Rdr2Dir "x64\audio\sfx"
@"
$sfxDir\ANIMALS_HORSES.rpf||$rawOut\horses|20
$sfxDir\RESIDENT.rpf||$rawOut\resident|30
$sfxDir\SS_AM.rpf||$rawOut\arthur_ss|35
"@ | Set-Content (Join-Path $binDir "jobs.txt") -Encoding ASCII

Write-Host "Running rdr2_extract.exe (make sure RDR2 is open at the title screen if keys aren't cached yet)..." -ForegroundColor Cyan
Push-Location $binDir
& .\rdr2_extract.exe
Pop-Location

$horseDst = Join-Path $shadesAudio "horse"
$greetDst = Join-Path $shadesAudio "arthur\greet"
$combatDst = Join-Path $shadesAudio "arthur\combat"
New-Item -ItemType Directory -Force -Path $horseDst, $greetDst, $combatDst | Out-Null

$count = 0
foreach ($awc in (Get-ChildItem "$rawOut\horses" -Filter "*.awc" -ErrorAction SilentlyContinue)) {
    for ($s = 1; $s -le 6; $s++) {
        $dst = Join-Path $horseDst ("rdr2_" + $awc.BaseName + "_$s.wav")
        & $vgm -s $s -o $dst $awc.FullName 2>$null | Out-Null
        if (Test-Path $dst) { $count++ }
    }
}
foreach ($awc in (Get-ChildItem "$rawOut\arthur_ss" -Filter "*.awc" -ErrorAction SilentlyContinue | Select-Object -First 15)) {
    for ($s = 1; $s -le 4; $s++) {
        $dst = Join-Path $greetDst ("rdr2_" + $awc.BaseName + "_$s.wav")
        & $vgm -s $s -o $dst $awc.FullName 2>$null | Out-Null
        if (Test-Path $dst) { $count++ }
    }
}
Write-Host "Extracted & decoded $count real RDR2 .wav clips into $shadesAudio!" -ForegroundColor Green
Write-Host "Now click 'Reload ShadesAudio .wav Pack' in ShadesMenu -> Player -> Arthur Morgan & Horse (Exp.)!" -ForegroundColor Yellow
