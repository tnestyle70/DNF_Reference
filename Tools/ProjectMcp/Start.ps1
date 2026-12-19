$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$python = Join-Path $root 'out\ProjectMcp\venv\Scripts\python.exe'

if (!(Test-Path -LiteralPath $python -PathType Leaf)) {
    throw 'Tools/ProjectMcp/Setup.ps1을 먼저 실행하세요.'
}

# PowerShell은 프로토콜의 바이트를 변환하지 않는다. 서버가 표준 입력과 출력을 직접 소유한다.
& $python -E -s -B -X utf8 (Join-Path $PSScriptRoot 'server.py')
exit $LASTEXITCODE
