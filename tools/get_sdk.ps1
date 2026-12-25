# Fetches what the build needs from the public POEFixer repositories, at fixed commits:
# the plugin SDK, Dear ImGui and stb_image, the build settings and FarmCounter's zone catalog.
# Files that are already there are kept.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = Split-Path $PSScriptRoot -Parent
$temp = Join-Path ([IO.Path]::GetTempPath()) ('uc_sdk_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temp | Out-Null

function Get-Repo($name, $sha) {
    $zip = Join-Path $temp "$name.zip"
    Invoke-WebRequest -UseBasicParsing "https://codeload.github.com/POEFixer/$name/zip/$sha" -OutFile $zip
    Expand-Archive $zip $temp
    Join-Path $temp "$name-$sha"
}
function Copy-Missing($from, $to) {
    if (Test-Path $to) { return }
    New-Item -ItemType Directory -Force (Split-Path $to -Parent) | Out-Null
    Copy-Item $from $to -Recurse
}

try {
    $sdk = Get-Repo 'ExamplePlugin' 'f7c4e21a0ea602aba08c5a88e21d1115d59b911d'
    $farm = Get-Repo 'FarmCounter' '4a8f1b490f299ceaf0303f11a27ae339fde427a8'
    foreach ($f in 'POEFixer\plugin_sdk', 'POEFixer\imgui', 'Directory.Build.props', 'Directory.Build.targets') {
        Copy-Missing (Join-Path $sdk $f) (Join-Path $root $f)
    }
    Copy-Missing (Join-Path $farm 'POEFixer\imgui\stb_image.h') (Join-Path $root 'POEFixer\imgui\stb_image.h')
    foreach ($f in 'ZoneCatalog.h', 'ZoneCatalog.generated.h', 'ZoneClassify.h') {
        Copy-Missing (Join-Path $farm "Plugins\FarmCounter\src\$f") (Join-Path $root "Plugins\UniqueCounter\src\$f")
    }
    Write-Host 'SDK ready.'
} finally {
    Remove-Item -Recurse -Force $temp
}
