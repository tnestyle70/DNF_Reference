# Editor가 출력한 원본 카운터는 그대로 보존한다. 통계치는 같은 프레임의 표본끼리만 비교한다.
param([switch]$UseExisting)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path

function Get-ProfileStatistic([double[]]$Values) {
	if (!$Values.Count) { return '표본 없음' }
	$sorted = @($Values | Sort-Object)
	$mean = ($sorted | Measure-Object -Average).Average
	$median = ($sorted[[math]::Floor(($sorted.Count - 1) / 2)] + $sorted[[math]::Floor($sorted.Count / 2)]) / 2
	$p95 = $sorted[[math]::Ceiling($sorted.Count * .95) - 1]
	return ('평균 {0:F4}, 중앙값 {1:F4}, P95 {2:F4} µs' -f $mean, $median, $p95)
}

function Get-ProfileReport([string]$File, [int]$Calls) {
	$rows = @(Import-Csv -LiteralPath $File -Encoding UTF8)
	if ($rows.Count -ne 1000) { throw "Unexpected sample count in $File" }
	$gpu = @($rows | Where-Object gpu_status -eq 'ok')
	$groups = @($rows | Group-Object draw_calls)
	"## 같은 위치에 ${Calls}장 재생"
	""
	"장치는 $($rows[0].adapter), QPC 주파수는 $($rows[0].qpc_frequency) Hz입니다."
	""
	"프레임별 DrawIndexed 호출 수와 표본 수"
	foreach ($group in $groups) {
		"- $($group.Name)회가 $($group.Count)프레임"
	}
	""
	foreach ($phase in @('playback', 'draw')) {
		$qpc = $phase + '_qpc_ms'
		$tick = $phase + '_tick_ms'
		$values = @($rows | ForEach-Object { 1000.0 * [double]$_.$qpc })
		$errors = @($rows | ForEach-Object { 1000.0 * [math]::Abs([double]$_.$qpc - [double]$_.$tick) })
		$zeros = @($rows | Where-Object { [double]$_.$tick -eq 0 }).Count
		$mean = ($errors | Measure-Object -Average).Average
		$title = if ($phase -eq 'playback') { 'CPU 재생과 그리기 목록 구성' } else { 'CPU DX11 제출' }
		"- $title QPC $(Get-ProfileStatistic $values)"
		"  - GetTickCount가 0ms인 표본 $zeros / $($rows.Count), 두 시계의 평균 절대 차이 $([math]::Round($mean,4)) µs"
	}
	$gpuValues = @($gpu | ForEach-Object { 1000.0 * [double]$_.gpu_ms })
	"- GPU 제출 구간 $(Get-ProfileStatistic $gpuValues). 유효 표본 $($gpu.Count) / $($rows.Count)"
	""
}

Push-Location $root
try {
	if (!$UseExisting) {
		$process = Start-Process -FilePath .\Bin\ClientEditor.exe -ArgumentList '--profile' -WindowStyle Hidden -Wait -PassThru
		if ($process.ExitCode -ne 0) { throw "Editor --profile failed ($($process.ExitCode))" }
	}
	$lines = @(
		'# DX11 이펙트 미리보기 시간'
		''
		(Get-Content out/Profiler/run.txt -Encoding utf8)
		''
		'클립 시각을 지정하고 60프레임을 먼저 그린 뒤 각 조건에서 1,000프레임을 기록했다. 한 장과 32장은 같은 효과를 동일한 위치에 겹친 조건이다.'
		''
		'QPC와 GetTickCount는 같은 CPU 구간을 잰다. 두 값의 차이는 시계 간 차이이며 실제 시간에 대한 절대 오차로 단정할 수 없다. GPU는 유효한 타임스탬프만 사용했다. 프레임 표시, 서버와 파일 입출력은 제외했다.'
		''
		Get-ProfileReport 'out/Profiler/effects.csv' 1
		Get-ProfileReport 'out/Profiler/effects32.csv' 32
	)
	$lines | Set-Content -LiteralPath out/Profiler/summary.md -Encoding utf8
	$lines
}
finally {
	Pop-Location
}
