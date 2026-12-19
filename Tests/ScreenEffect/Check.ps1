$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 installation missing.' }
Push-Location $root
try {
    & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
    # Build the same Engine.dll and effect used by the product in an isolated output folder.
    $build = Join-Path $vs 'MSBuild\Current\Bin\amd64\MSBuild.exe'
    $out = Join-Path $root 'out\ScreenEffect'
    & $build Engine\Default\Engine.vcxproj /nologo /v:minimal /p:Configuration=Release /p:Platform=x64 `
        "/p:OutDir=$out\" "/p:IntDir=$out\Engine\"
    if ($LASTEXITCODE) { throw 'Engine build failed.' }

    # The atlas goes through the same WIC loader as the field sprites.
    Add-Type -AssemblyName System.Drawing
    $atlas = [System.Drawing.Bitmap]::new(4, 1)
    try {
        $atlas.SetPixel(0, 0, [System.Drawing.Color]::Lime)
        $atlas.SetPixel(1, 0, [System.Drawing.Color]::Red)
        $atlas.SetPixel(2, 0, [System.Drawing.Color]::Blue)
        $atlas.SetPixel(3, 0, [System.Drawing.Color]::Lime)
        $atlas.Save((Join-Path $out 'PointAtlas.png'), [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally {
        $atlas.Dispose()
    }

    & cl.exe /nologo /std:c++20 /MD /EHsc /utf-8 /bigobj /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN `
        /IEngine\Public /ICore\Public /Foout\ScreenEffect\ /Feout\ScreenEffect\CheckScreen.exe `
        Tests\ScreenEffect\CheckScreen.cpp out\ScreenEffect\Engine.lib d3d11.lib ole32.lib
    if ($LASTEXITCODE) { throw 'Screen shader test build failed.' }
    & .\out\ScreenEffect\CheckScreen.exe
    if ($LASTEXITCODE) { throw 'Screen shader readback failed.' }
}
finally {
    Pop-Location
}
