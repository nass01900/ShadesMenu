param(
    [switch]$DebugBuild,
    [string]$SdkDir = "",
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $SdkDir) {
    $SdkDir = if ($env:SHVI_SDK_DIR) { $env:SHVI_SDK_DIR } else { Join-Path $root "..\ScriptHookVI_v1.0_Public_Release\sdk" }
}
if (-not $OutDir) {
    $OutDir = if ($env:SHVI_SCRIPTS_DIR) { $env:SHVI_SCRIPTS_DIR } else { Join-Path $root "..\ScriptHookVI_v1.0_Public_Release\scripts" }
}
$sdkDir = $SdkDir
$outDir = $OutDir
$buildDir = Join-Path $root "build"

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$vswhere = "C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found; install VS 2022 Build Tools." }
$vsPath = (& $vswhere -latest -products * -property installationPath).Trim()
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found at $vcvars" }

# Keep log action names in sync with the ActionId enum (committed .inc is used if Python is missing)
$py = Get-Command python -ErrorAction SilentlyContinue
if ($py) {
    & $py.Source (Join-Path $root "tools\gen_action_names.py")
    if ($LASTEXITCODE -ne 0) { throw "gen_action_names.py failed" }
}

$sources = Get-ChildItem -Path (Join-Path $root "src") -Recurse -Filter "*.cpp" |
    Sort-Object FullName |
    ForEach-Object { "`"$($_.FullName)`"" }

# /Z7 = debug info stored in each .obj (no mspdbsrv.exe helper process, which antivirus can block and hang cl.exe)
$optFlag = if ($DebugBuild) { "/Od /Z7 /D_DEBUG" } else { "/O2 /Z7 /DNDEBUG" }
$stagedAsi = Join-Path $buildDir "ShadesMenu.asi"
$outAsi = Join-Path $outDir "ShadesMenu.asi"
$libPath = Join-Path $sdkDir "ScriptHookVI.lib"

$cmd = "`"$vcvars`" >nul && cl.exe /nologo /std:c++20 /utf-8 /EHa /W3 /MD /LD $optFlag /I`"$sdkDir`" /I`"$(Join-Path $root 'src')`" /Fo`"$buildDir\\`" /Fe`"$stagedAsi`" $($sources -join ' ') `"$libPath`" user32.lib winmm.lib /link /DEBUG /OPT:REF /OPT:ICF /PDB:`"$buildDir\ShadesMenu.pdb`" /MAP:`"$buildDir\ShadesMenu.map`""

Write-Host "Building ShadesMenu.asi (x64)..." -ForegroundColor Cyan
cmd.exe /c $cmd
if ($LASTEXITCODE -ne 0) {
    throw "Compilation failed with exit code $LASTEXITCODE"
}

$fi = Get-Item $stagedAsi
Write-Host ("Compiled & linked: {0} ({1:N0} bytes)" -f $fi.FullName, $fi.Length) -ForegroundColor Green

try {
    Copy-Item -Path $stagedAsi -Destination $outAsi -Force -ErrorAction Stop
    Write-Host ("Deployed to scripts: {0}" -f $outAsi) -ForegroundColor Green
} catch {
    Write-Host ("NOTE: {0} is currently locked by a running process (e.g., the game). Fresh binary is ready at {1} — unload/close the game and re-run build.ps1 or copy it over." -f $outAsi, $stagedAsi) -ForegroundColor Yellow
}

$catalogDst = Join-Path $outDir "ShadesCatalog.json"
$catalogSrc = Join-Path $root "..\Contentfolder\Menyoo-DX12-v3.1.0-Windows-x64\config\names.json"
if ((-not (Test-Path $catalogDst)) -and (Test-Path $catalogSrc)) {
    Copy-Item -Path $catalogSrc -Destination $catalogDst -Force
    Write-Host ("Deployed external catalog: {0}" -f $catalogDst) -ForegroundColor Green
}
