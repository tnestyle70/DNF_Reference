param([ValidateSet('Debug','Release')][string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 installation missing.' }
Push-Location $root
try {
    & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
    & msbuild.exe Server\Default\Server.vcxproj /nologo /v:minimal /p:Configuration=$Configuration /p:Platform=x64
    if ($LASTEXITCODE) { throw 'Server and Shared build failed.' }

    # 게임 창을 띄우지 않고 제품의 패킷 송수신 경로를 그대로 연결한다.
    $bin = "Build\Bin\$Configuration"
    $obj = "Build\Intermediate\Harness\$Configuration"
    New-Item -ItemType Directory -Force -Path $obj, $bin | Out-Null
    $runtime = if ($Configuration -eq 'Debug') { '/MDd', '/D_DEBUG' } else { '/MD', '/DNDEBUG' }
    $tests = Get-ChildItem -LiteralPath "$PSScriptRoot\Private" -Filter '*.cpp' -File | Select-Object -ExpandProperty FullName
    $sources = 'Client\Private\NetworkManager.cpp', 'Client\Private\NetworkManager_Send.cpp',
        'Client\Private\NetworkManager_Receive.cpp', 'Client\Private\Replication.cpp'

    # 제품 서버에서 만든 객체를 그대로 링크한다. 이전 빌드의 폐기된 obj나 두 번째 진입점은 제외한다.
    [xml]$project = Get-Content -LiteralPath 'Server\Default\Server.vcxproj' -Raw -Encoding UTF8
    $serverObjects = foreach ($entry in $project.Project.ItemGroup.ClCompile) {
        if ($entry.Include -and $entry.Include -notlike '*\Main.cpp') {
            Join-Path "out\Server\$Configuration" ([IO.Path]::GetFileNameWithoutExtension($entry.Include) + '.obj')
        }
    }
    $options = '/nologo', '/MP3', '/std:c++20', '/EHsc', '/utf-8', '/bigobj', '/W4',
        '/IShared\Public', '/IServer\Public', '/IClient\Public', '/IEngine\Public', '/ICore\Public',
        '/IExternal\nlohmann', "/Fo$obj\"
    & cl.exe @options @runtime /c /DNOMINMAX /DWIN32_LEAN_AND_MEAN @sources
    if ($LASTEXITCODE) { throw 'Network source compilation failed.' }
    $objects = $sources | ForEach-Object { Join-Path $obj ([IO.Path]::GetFileNameWithoutExtension($_) + '.obj') }
    $linkOptions = if ($Configuration -eq 'Debug') { '/link','/DEBUG:FULL','/INCREMENTAL' }
    & cl.exe @options @runtime "/Fe$bin\Harness.exe" @tests @objects @serverObjects "$bin\Shared.lib" ws2_32.lib winsqlite3.lib bcrypt.lib ole32.lib @linkOptions
    if ($LASTEXITCODE) { throw 'Harness build failed.' }
}
finally {
    Pop-Location
}
