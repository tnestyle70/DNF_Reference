$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 installation missing.' }
Push-Location $root
try {
    & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
    New-Item -ItemType Directory -Force -Path out\MapGrid | Out-Null
    & cl.exe /nologo /std:c++20 /EHsc /utf-8 /bigobj /W4 /IClientEditor\Public /IShared\Public /Foout\MapGrid\ /Feout\MapGrid\MapGridTests.exe Tests\MapGrid\MapGridTests.cpp ClientEditor\Private\MapGrid.cpp Shared\Private\MapData.cpp
    if ($LASTEXITCODE) { throw 'Map Tool test build failed.' }
    & .\out\MapGrid\MapGridTests.exe
    if ($LASTEXITCODE) { throw 'Map Tool projection or editing check failed.' }
}
finally {
    Pop-Location
}
