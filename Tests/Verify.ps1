[CmdletBinding(DefaultParameterSetName='Structure')]
param(
    [Parameter(ParameterSetName='Server')][switch]$ServerOnly,
    [Parameter(ParameterSetName='Structure')][switch]$StructureOnly
)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $cook = Join-Path (Get-Location) 'Bin/Cook.exe'
    function Invoke-CookTest([string]$testFile) {
        if (Get-Command py.exe -ErrorAction SilentlyContinue) {
            & py.exe -3 $testFile
        } else {
            & python.exe $testFile
        }
        if ($LASTEXITCODE) { throw "Cook regression: $testFile" }
    }
    function Test-Server {
        & (Join-Path $PSScriptRoot 'Harness\Build.ps1')
        $harness = Join-Path (Get-Location) 'Build/Bin/Release/Harness.exe'
        & $harness protocol
        if ($LASTEXITCODE) { throw 'Shared protocol' }
        & $harness character
        if ($LASTEXITCODE) { throw 'Character and practice DB isolation' }
        & $harness venus
        if ($LASTEXITCODE) { throw 'Venus gates and rewards' }
        & $harness harbor
        if ($LASTEXITCODE) { throw 'Harbor raid gates and attacks' }
        & $harness party
        if ($LASTEXITCODE) { throw 'Party membership' }
        & $harness chat
        if ($LASTEXITCODE) { throw 'Client chat loopback' }
        & $harness market
        if ($LASTEXITCODE) { throw 'Auction, trade and gift transactions' }
        & $harness duel
        if ($LASTEXITCODE) { throw 'Duel queue, attacks and outcome' }
        & $harness server
        if ($LASTEXITCODE) { throw 'native server and party' }
        Invoke-CookTest 'Tests/Cook/Verify.py'
        Invoke-CookTest 'Tests/Cook/VerifyData.py'
        Invoke-CookTest 'Tests/Cook/VerifyPackage.py'
    }
    if ($ServerOnly) {
        Test-Server
        return
    }
    [xml]$sln = [IO.File]::ReadAllText((Resolve-Path DNF_Reference.slnx))
    # 컴파일 성공만으로는 솔루션 탐색기에 사라진 원본이나 이름을 바꾸기 전의 필터를 알 수 없다.
    foreach ($project in $sln.Solution.Project) {
        $file = Get-Item -LiteralPath $project.Path
        [xml]$build = [IO.File]::ReadAllText($file.FullName)
        [xml]$view = [IO.File]::ReadAllText($file.FullName + '.filters')
        $folders = @{}
        foreach ($item in $view.SelectNodes('//*[local-name()="Filter" and @Include]')) {
            $folders.Add($item.GetAttribute('Include'), $true)
        }
        $files = @{}
        foreach ($entry in $build.SelectNodes('//*[@Include]')) {
            if ($entry.LocalName -notin 'ClCompile','ClInclude','FxCompile','ProjectReference','None') { continue }
            $path = $entry.GetAttribute('Include')
            if (!(Test-Path -LiteralPath (Join-Path $file.DirectoryName $path) -PathType Leaf)) {
                throw "$($file.Name) missing file $path"
            }
            if ($entry.LocalName -ne 'ProjectReference') {
                $files.Add($path, $entry.LocalName)
            }
        }
        $count = $files.Count
        foreach ($entry in $view.SelectNodes('//*[@Include]')) {
            if ($entry.LocalName -eq 'Filter') { continue }
            $path = $entry.GetAttribute('Include')
            if ($files[$path] -ne $entry.LocalName -or !$folders.ContainsKey([string]$entry.Filter)) {
                throw "$($file.Name) invalid or duplicate filter entry $path"
            }
            $files.Remove($path)
        }
        if ($files.Count) { throw "$($file.Name) missing filter entries $($files.Keys -join ', ')" }
        "$($file.BaseName) OK ($count files, $($folders.Count) filters)"
    }
    # 편집기는 Client가 만든 게임 객체를 링크한다. 두 번째 소스 목록이나 조건부 클래스가 다시 생기면 실패한다.
    [xml]$toolProject = Get-Content -Encoding UTF8 -Raw ClientEditor/Default/ClientEditor.vcxproj
    $duplicate = $toolProject.SelectNodes('//*[local-name()="ClCompile" and @Include]') |
        Where-Object { $_.GetAttribute('Include') -match '[/\\]Client[/\\]' }
    $clientRef = $toolProject.SelectNodes('//*[local-name()="ProjectReference"]') |
        Where-Object { $_.GetAttribute('Include') -match '[/\\]Client\.vcxproj$' }
    if ($duplicate -or !$clientRef -or !$toolProject.OuterXml.Contains('ClientRuntime.lib')) {
        throw 'ClientEditor must link the Client runtime and compile only tool-side sources.'
    }
    $sources = Get-ChildItem -Path Client/Public,Client/Private,Client/Default,Engine/Public,Engine/Private,Shared/Public,Shared/Private,Server/Public,Server/Private -File |
        Where-Object { $_.Extension -in '.h','.cpp','.vcxproj' }
    $forbidden = 'DnfStudio|DNF_\w*EDITOR|#include\s*[<"](ClientEditor|EditorSession|imgui)\.h'
    $leak = $sources | Select-String -Encoding UTF8 -Pattern $forbidden | Select-Object -First 1
    if ($leak) { throw "Tool dependency in game code: $leak" }
    'Client runtime and tool separation OK'
    if ($StructureOnly) { return }
    $sources = Get-Content -LiteralPath Assets/선별_출처.json -Encoding UTF8 -Raw | ConvertFrom-Json
    foreach ($entry in $sources) {
        $hash = (Get-FileHash -LiteralPath $entry.file -Algorithm SHA256).Hash
        if ($hash -ne $entry.sha256) { throw ("Resource hash mismatch: " + $entry.file) }
    }
    "Selected DNF frames OK ($($sources.Count))"
    # 설치된 UI는 편집기 분류표의 같은 상대 ID로 찾아야 한다. 누락이나 예전 위치에 남은 복제본도 검출한다.
    $uiIndex = Get-Content -LiteralPath Assets/UI_출처.json -Encoding UTF8 -Raw | ConvertFrom-Json
    $resourceRoot = (Resolve-Path Resource).Path
    $uiFiles = Get-ChildItem Resource/UI -Recurse -File | ForEach-Object { $_.FullName.Substring($resourceRoot.Length+1).Replace('\','/') }
    if (Compare-Object ($uiFiles | Sort-Object) ($uiIndex.id | Sort-Object)) { throw 'UI catalog and installed files differ.' }
    foreach ($entry in $uiIndex) {
        if ((Get-FileHash -LiteralPath (Join-Path Resource $entry.id)).Hash -ne $entry.sha256) { throw ("UI image hash: " + $entry.id) }
    }
    $appearance = Get-Content -LiteralPath Assets/브레이커_장비_출처.json -Encoding UTF8 -Raw | ConvertFrom-Json
    $trial = Get-Content -LiteralPath Assets/수련장_출처.json -Encoding UTF8 -Raw | ConvertFrom-Json
    foreach ($art in $appearance.outputs.PSObject.Properties) {
        if ((Get-FileHash -LiteralPath (Join-Path Resource $art.Name)).Hash -ne $art.Value) { throw ("Appearance hash: " + $art.Name) }
    }
    foreach ($art in $trial.outputs.PSObject.Properties) {
        if ((Get-FileHash -LiteralPath (Join-Path Resource/Trial $art.Name)).Hash -ne $art.Value) { throw ("Trial hash: " + $art.Name) }
    }
    "UI index and source hashes OK ($($uiIndex.Count) UI files, $(@($appearance.outputs.PSObject.Properties).Count) appearance outputs, $(@($trial.outputs.PSObject.Properties).Count) training outputs)"
    & $cook venus
    if ($LASTEXITCODE) { throw 'Venus patterns' }
    & $cook verify
    if ($LASTEXITCODE) { throw 'resource sources and cooked hashes' }
    & $cook check
    if ($LASTEXITCODE) { throw 'catalog' }
    Test-Server
    & (Join-Path $PSScriptRoot 'MapGrid\Check.ps1')
    & (Join-Path $PSScriptRoot 'Effects\CheckPlayback.ps1')
    & (Join-Path $PSScriptRoot 'ScreenEffect\Check.ps1')
    $nativeStudio = Start-Process -FilePath .\Bin\ClientEditor.exe -ArgumentList '--check' -WindowStyle Hidden -Wait -PassThru
    if ($nativeStudio.ExitCode) { throw 'native Dear ImGui WARP and workbench checks' }
    Get-Content -LiteralPath 'out/StudioValidation/check.txt'
    $q = 'out/editor-'+[guid]::NewGuid().ToString()+'.json'
    New-Item -Type Directory -Path out -Force | Out-Null
    $p = Start-Process -FilePath .\Bin\ClientEditor.exe -ArgumentList @('--roundtrip',$q) -Wait -PassThru -WindowStyle Hidden
    if ($p.ExitCode) { throw 'editor JSON' }
    & $cook compare $q 'Tool/Documents/game.json'
    if ($LASTEXITCODE) { throw 'editor data changed' }
    'Editor roundtrip OK'
    $p = Start-Process -FilePath .\Bin\ClientEditor.exe -ArgumentList '--check-resources' -Wait -PassThru -WindowStyle Hidden
    if ($p.ExitCode) { throw 'editor resource bindings' }
    'Editor resource bindings OK'
    $p = Start-Process -FilePath .\Bin\Launcher.exe -ArgumentList '--check' -WindowStyle Hidden -Wait -PassThru
    if ($p.ExitCode) { throw 'launcher manifest' }
    $m = [IO.File]::ReadAllText((Resolve-Path Manifest.json)) | ConvertFrom-Json
    "Launcher hashes OK ($($m.files.Count))"
    'PASS'
} finally { Pop-Location }
