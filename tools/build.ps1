# Checks the texts, runs the self-test, builds the plugin and packs UniqueCounter.zip as
# POE2Fixer's Plugin Manager expects it: Plugins/UniqueCounter/UniqueCounter.dll + lang/.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
function Test-Exit($what) { if ($LASTEXITCODE -ne 0) { throw "$what failed ($LASTEXITCODE)" } }

& "$PSScriptRoot\get_sdk.ps1"
node tools\gen_lang.js Plugins\UniqueCounter; Test-Exit 'gen_lang'
node tools\check_lang.js Plugins\UniqueCounter; Test-Exit 'check_lang'

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio 2022 (or its Build Tools) with C++ is needed' }

$out = Join-Path $root 'x64\tests'
New-Item -ItemType Directory -Force $out | Out-Null
$bat = Join-Path $out 'build.bat'
@"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++20 /EHsc /W4 /permissive- /utf-8 /MP /I Plugins\UniqueCounter\src tests\UniqueCounterTests.cpp Plugins\UniqueCounter\src\UniqueTracker.cpp /Fox64\tests\ /Fe:x64\tests\UniqueCounterTests.exe
"@ | Set-Content -Encoding ascii $bat
cmd /c $bat; Test-Exit 'test build'
& "$out\UniqueCounterTests.exe"; Test-Exit 'self-test'

& "$vs\MSBuild\Current\Bin\MSBuild.exe" UniqueCounter.sln /p:Configuration=Release /p:Platform=x64 /m /nologo /v:minimal
Test-Exit 'plugin build'

# Written entry by entry: Compress-Archive of Windows PowerShell stores backslashes.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$zip = Join-Path $root 'x64\UniqueCounter.zip'
if (Test-Path $zip) { Remove-Item $zip }
$archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
try {
    $built = Join-Path $root 'x64\Release\Plugins\UniqueCounter'
    foreach ($f in 'UniqueCounter.dll', 'lang/en.json', 'lang/ru.json') {
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, (Join-Path $built $f), "Plugins/UniqueCounter/$f")
    }
} finally { $archive.Dispose() }
Write-Host "Packed $zip"
