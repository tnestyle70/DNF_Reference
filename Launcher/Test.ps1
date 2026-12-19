$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$temp = Join-Path $PSScriptRoot ('test-' + [guid]::NewGuid().ToString('N'))
$bin = Join-Path $temp 'Bin'
$data = Join-Path $temp 'Data'
$server = Join-Path $temp 'Server'
$exe = Join-Path $bin 'Launcher.exe'

function Test-Code([string]$Mode, [int]$Expected) {
    $process = Start-Process -FilePath $exe -ArgumentList $Mode -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode -ne $Expected) { throw "$Mode expected $Expected got $($process.ExitCode)" }
    Write-Host "PASS $Mode ($Expected)"
}

try {
    $null = New-Item -ItemType Directory -Path $bin, $data, $server
    Copy-Item -LiteralPath (Join-Path $root 'Bin\Launcher.exe') -Destination $exe
    # 실제 설치본 파일은 그대로 두고 최초 실행, 구버전 글꼴만 존재, 바탕체 설치 순서로 검사한다.
    Test-Code '--check-fonts' 4
    $fontDir = Join-Path $temp 'Resource\Font'
    $null = New-Item -ItemType Directory -Path $fontDir -Force
    Copy-Item -LiteralPath (Join-Path $root 'Resource\Font\DNFForgedBlade-Light.ttf') -Destination $fontDir
    Test-Code '--check-fonts' 4
    Copy-Item -LiteralPath (Join-Path $root 'Resource\Font\batang.ttc') -Destination $fontDir
    Test-Code '--check-fonts' 0
    Copy-Item -LiteralPath (Join-Path $root 'Data\runtime.json') -Destination $data
    # 설치본의 Data/runtime.json을 쓰는 서버는 시작할 때 바니타스 패턴 두 개도 읽는다.
    $patterns = Join-Path $temp 'Resource\Paradox\Vanitas'
    $null = New-Item -ItemType Directory -Path $patterns -Force
    foreach ($name in @('front.json', 'scatter.json')) {
        Copy-Item -LiteralPath (Join-Path $root "Resource\Paradox\Vanitas\$name") -Destination $patterns
    }
    Copy-Item -LiteralPath (Join-Path $root 'Bin\Server.exe') -Destination $bin
    $utf8 = [System.Text.UTF8Encoding]::new($false)
    $manifest = Join-Path $temp 'Manifest.json'
    $runtime = Join-Path $data 'runtime.json'
    $sha = (Get-FileHash -LiteralPath $runtime -Algorithm SHA256).Hash.ToLowerInvariant()
    $json = @{files = @(@{path='Data/runtime.json'; sha256=$sha})} | ConvertTo-Json -Depth 5
    [IO.File]::WriteAllText($manifest, $json, $utf8)
    Test-Code '--check' 0
    [IO.File]::WriteAllText($manifest, $json.Replace($sha, ('0' * 64)), $utf8)
    Test-Code '--check' 1
    [IO.File]::WriteAllText($manifest, $json.Replace('Data/runtime.json', '../runtime.json'), $utf8)
    Test-Code '--check' 1
    [IO.File]::WriteAllText($manifest, $json, $utf8)
    $ports = [Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties()
    if (($ports.GetActiveTcpListeners().Port -contains 17840) -or ($ports.GetActiveUdpListeners().Port -contains 17841)) {
        Write-Host 'SKIP lifecycle because a port is already in use'
    } else {
        Test-Code '--ping' 3
        Test-Code '--probe-server' 0
        Test-Code '--ping' 3
        if (!(Test-Path -LiteralPath (Join-Path $server 'Save\Players.sqlite'))) { throw 'No test DB was created.' }
        Write-Host 'PASS isolated server start, protocol v4 pong, stdin shutdown'
    }
} finally {
    if (Test-Path -LiteralPath $temp) {
        $actual = (Resolve-Path -LiteralPath $temp).Path
        if ((Split-Path $actual -Parent) -eq $PSScriptRoot -and
            (Split-Path $actual -Leaf) -match '^test-[a-f0-9]{32}$') {
            Remove-Item -LiteralPath $actual -Recurse -Force
        }
    }
}
