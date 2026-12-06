param([string]$PackageDirectory, [switch]$TSF, [switch]$SettingsOnly, [switch]$Responses, [switch]$TSFOnly, [switch]$EmojiOnly, [switch]$EnhancementOnly, [switch]$PersonalOnly, [switch]$LocalRankOnly, [string]$DataDirectory)
$ErrorActionPreference = 'Stop'
$testRoot = Split-Path -Parent $PSScriptRoot
if (-not $PackageDirectory) { $PackageDirectory = 'release/Gray-IME-' + (Get-Content -Raw -LiteralPath (Join-Path $testRoot 'VERSION')).Trim() }
$testPackagePath = if ([IO.Path]::IsPathRooted($PackageDirectory)) { $PackageDirectory } else { Join-Path $testRoot $PackageDirectory }
$testPackage = (Resolve-Path -LiteralPath $testPackagePath).Path
$testDirectory = Join-Path $testRoot ('runtime/frontend-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
if ($DataDirectory) { $testDirectory = (Resolve-Path -LiteralPath $DataDirectory).Path }
New-Item -ItemType Directory -Force -Path $testDirectory | Out-Null
$readyFile = Join-Path $testDirectory ('fixture-' + [Guid]::NewGuid().ToString('N') + '.json')
$fixtureProcess = $null
try {
    $fixtureProcess = Start-Process -FilePath (Join-Path $testRoot 'build/gray-fixture.exe') -ArgumentList @('--ready-file', $readyFile) -WindowStyle Hidden -PassThru
    $readyDeadline = (Get-Date).AddSeconds(8)
    while (-not (Test-Path -LiteralPath $readyFile)) {
        if ($fixtureProcess.HasExited -or (Get-Date) -gt $readyDeadline) { throw '模拟接口未就绪' }
        Start-Sleep -Milliseconds 40
    }
    $fixture = Get-Content -Raw -LiteralPath $readyFile | ConvertFrom-Json
    if (-not $fixture.fixture -or -not $fixture.endpoint.StartsWith('http://127.0.0.1:')) { throw '验证只能使用本机模拟接口' }
    $testEndpoint = if ($Responses) { $fixture.endpoint.TrimEnd('/') + '/v1/responses' } else { $fixture.endpoint }
    $probeArguments = @($testPackage, $testDirectory, $testEndpoint)
    if ($TSFOnly) { $probeArguments += '--tsf-only' }
    elseif ($TSF) { $probeArguments += '--tsf' }
    elseif ($SettingsOnly) { $probeArguments += '--settings-only' }
    elseif ($EmojiOnly) { $probeArguments += '--emoji-only' }
    elseif ($EnhancementOnly) { $probeArguments += '--enhancement-only' }
    elseif ($PersonalOnly) { $probeArguments += '--personal-only' }
    elseif ($LocalRankOnly) { $probeArguments += '--local-rank-only' }
    & (Join-Path $testRoot 'build/gray-frontend-probe.exe') @probeArguments
    if ($LASTEXITCODE -ne 0) { throw "前端验证退出码为 $LASTEXITCODE，记录位于 $testDirectory" }
} finally {
    if ($fixtureProcess -and -not $fixtureProcess.HasExited) { Stop-Process -Id $fixtureProcess.Id -Force }
    $processFile = Join-Path $testDirectory 'processes.json'
    if (Test-Path -LiteralPath $processFile) {
        $owned = Get-Content -Raw -LiteralPath $processFile | ConvertFrom-Json
        $serverProcess = Get-Process -Id $owned.server_pid -ErrorAction SilentlyContinue
        if ($serverProcess -and $serverProcess.Path -eq (Join-Path $testPackage 'GrayIMEServer.exe')) { Stop-Process -Id $serverProcess.Id -Force }
    }
    $remaining = Get-CimInstance Win32_Process -Filter "Name='gray-assist.exe'"
    foreach ($candidate in $remaining) {
        if ($candidate.ExecutablePath -eq (Join-Path $testPackage 'gray-assist.exe') -and $candidate.CommandLine.Contains($testDirectory)) {
            Stop-Process -Id $candidate.ProcessId -Force
        }
    }
}
Write-Output "前端报告：$testDirectory\frontend-report.json"
