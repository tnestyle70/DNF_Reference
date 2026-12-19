$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

# 게임 프로젝트의 빌드 이벤트와 패키지 작업은 실행하지 않는다.
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..\..')).Path
$output = Join-Path $root 'out\ProjectMcp'
$intermediate = Join-Path $output 'ShaderProbeObj'
$binary = Join-Path $output 'ShaderProbe.exe'
New-Item -ItemType Directory -Force -Path $intermediate | Out-Null

$locator = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$install = & $locator -latest -products '*' -prerelease -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$install) {
    throw 'Visual Studio x64 C++ 도구를 찾지 못했습니다.'
}

$toolRoot = Join-Path $install 'VC\Tools\MSVC'
$toolset = Get-ChildItem -LiteralPath $toolRoot -Directory |
    Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'bin\Hostx64\x64\cl.exe') } |
    Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
$kitRoot = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
$sdk = Get-ChildItem -LiteralPath (Join-Path $kitRoot 'Include') -Directory |
    Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'um\d3d11.h') } |
    Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (!$toolset -or !$sdk) {
    throw 'MSVC 또는 Windows SDK의 헤더와 라이브러리를 확인하세요.'
}

$vc = $toolset.FullName
$tools = Join-Path $vc 'bin\Hostx64\x64'
$inc = $sdk.FullName
$lib = Join-Path $kitRoot "Lib\$($sdk.Name)"
$flags = @(
    '/nologo', '/std:c++20', '/utf-8', '/EHsc', '/MD', '/permissive-', '/O1', '/W4',
    '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN', '/DUNICODE', '/D_UNICODE', '/DNDEBUG',
    "/I$root\Engine\Public", "/I$root\Core\Public", "/I$root\External", "/I$root\External\Fx11\Include",
    "/I$vc\include", "/I$inc\ucrt", "/I$inc\shared", "/I$inc\um", "/I$inc\winrt"
)

$objects = @()
foreach ($unit in 'ShaderProbe', 'TexturePixel') {
    $object = Join-Path $intermediate "$unit.obj"
    & (Join-Path $tools 'cl.exe') @flags '/c' "/Fo$object" (Join-Path $PSScriptRoot "$unit.cpp")
    if ($LASTEXITCODE -ne 0) {
        throw "$unit.cpp 컴파일 실패"
    }
    $objects += $object
}

$linkFlags = @(
    '/NOLOGO', '/SUBSYSTEM:CONSOLE', '/MACHINE:X64', '/INCREMENTAL:NO', "/OUT:$binary",
    "/LIBPATH:$vc\lib\x64", "/LIBPATH:$lib\ucrt\x64", "/LIBPATH:$lib\um\x64",
    "$root\External\Fx11\Lib\x64\Effects11.lib", 'd3d11.lib', 'd3dcompiler.lib', 'dxguid.lib',
    'bcrypt.lib', 'kernel32.lib', 'user32.lib', 'advapi32.lib', 'ole32.lib'
)
& (Join-Path $tools 'link.exe') @linkFlags @objects
if ($LASTEXITCODE -ne 0) {
    throw 'ShaderProbe 링크 실패'
}

Write-Output $binary
