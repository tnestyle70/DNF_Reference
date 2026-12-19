[CmdletBinding()]
param([string]$Python, [switch]$Register, [switch]$SkipProbe)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$venv = Join-Path $root 'out\ProjectMcp\venv'
$serverPython = Join-Path $venv 'Scripts\python.exe'

if (!(Test-Path -LiteralPath $serverPython -PathType Leaf)) {
    if (!$Python) {
        $bundled = Join-Path $env:USERPROFILE '.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe'
        $Python = if (Test-Path -LiteralPath $bundled) { $bundled } else { 'python.exe' }
    }

    & $Python -c 'import sys; sys.exit(int(sys.version_info < (3,12)))'
    if ($LASTEXITCODE) { throw 'Python 3.12 이상을 -Python으로 지정하세요.' }

    & $Python -m venv $venv
    if ($LASTEXITCODE) { throw '가상 환경을 생성하지 못했습니다.' }
}

& $serverPython -m pip install --disable-pip-version-check --only-binary=:all: -r (Join-Path $PSScriptRoot 'requirements.txt')
if ($LASTEXITCODE) { throw '로컬 MCP SDK 설치에 실패했습니다.' }

if (!$SkipProbe) {
    & (Join-Path $PSScriptRoot 'ShaderProbe\Build.ps1')
}

if ($Register) {
    # 기존 설정을 유지하고 등록되지 않은 프로젝트에만 같은 서버를 추가한다.
    $entry = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'server.toml'))
    foreach ($name in 'DNF_Reference', 'WintersEngine', 'NYPC', 'LostArk') {
        $folder = Join-Path (Split-Path -Parent $root) $name
        if (!(Test-Path -LiteralPath $folder -PathType Container)) { continue }

        $settings = Join-Path $folder '.codex'
        $file = Join-Path $settings 'config.toml'
        $current = if (Test-Path -LiteralPath $file) { [IO.File]::ReadAllText($file) } else { '' }
        if ($current -match '(?m)^\s*\[mcp_servers\.game_projects\]') { continue }

        New-Item -ItemType Directory -Path $settings -Force | Out-Null
        if ($current.Length) { [IO.File]::AppendAllText($file, [Environment]::NewLine) }
        [IO.File]::AppendAllText($file, $entry, [Text.UTF8Encoding]::new($false))
        Write-Output "$name  $file"
    }
}

