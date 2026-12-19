$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 installation missing.' }
Push-Location $root
try {
    & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
    New-Item -ItemType Directory -Force -Path out\Effects\Playback | Out-Null
    Copy-Item -LiteralPath Build\Bin\Release\Engine.dll -Destination out\Effects\Playback\Engine.dll
    # 이름을 바꾼 클래스의 이전 obj가 남아 있을 수 있어 현재 편집기 프로젝트의 소스만 연결한다.
    # Effect.cpp는 CheckPlayback.cpp가 음원 호출 계수기와 함께 한 번만 컴파일한다.
    $sources = 'EffectCatalog','Effect_Cast','Effect_Breaker','Effect_Venus','SpriteAsset' | ForEach-Object { "Client\Private\$_.cpp" }
    $sources += 'ClientEditor\Private\Resources.cpp', 'ClientEditor\Private\EffectShowcase.cpp'
    $compiled = @($sources | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) })
    [xml]$project = Get-Content ClientEditor\Default\ClientEditor.vcxproj -Raw -Encoding UTF8
    $editor = foreach ($entry in $project.SelectNodes('//*[local-name()="ClCompile" and @Include]')) {
        $name = [IO.Path]::GetFileNameWithoutExtension($entry.GetAttribute('Include'))
        if ($name -in $compiled -or $name -eq 'EditorMain') { continue }
        $obj = "out\ClientEditor\Release\$name.obj"
        if (!(Test-Path -LiteralPath $obj)) { throw "Build ClientEditor Release first. Missing $obj" }
        $obj
    }
    $libraries = 'user32.lib', 'gdi32.lib', 'd3d11.lib', 'dxgi.lib', 'd3dcompiler.lib', 'dwmapi.lib', 'imm32.lib',
                 'bcrypt.lib','ws2_32.lib','winsqlite3.lib','shlwapi.lib', 'windowscodecs.lib', 'winmm.lib', 'ole32.lib', 'shell32.lib',
                 'Build\Bin\Release\ClientRuntime.lib', 'Build\Bin\Release\Engine.lib', 'Build\Bin\Release\Shared.lib'
    & cl.exe /nologo /MP3 /std:c++20 /MD /EHsc /utf-8 /bigobj /W4 /Gy /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE `
        /IClientEditor\Public /IServer\Public /IServer\Private /ITool\Studio\External\imgui /IClient\Public /IClient\Private /IEngine\Public /ICore\Public /IShared\Public /IExternal\nlohmann `
        /Foout\Effects\Playback\ /Feout\Effects\Playback\CheckPlayback.exe Tests\Effects\CheckPlayback.cpp `
        @sources @editor @libraries /link /OPT:REF /SUBSYSTEM:CONSOLE
    if ($LASTEXITCODE) { throw 'Current effect playback build failed.' }
    & .\out\Effects\Playback\CheckPlayback.exe
    if ($LASTEXITCODE) { throw 'Current effect playback failed.' }
}
finally {
    Pop-Location
}
