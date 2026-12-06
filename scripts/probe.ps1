. (Join-Path $PSScriptRoot 'dev-env.ps1')
$probeId = [Guid]::NewGuid().ToString('N')
$probeRoot = Join-Path $grayRoot ('runtime/probe-' + $probeId)
$probeData = Join-Path $probeRoot 'data'
$probeLogs = Join-Path $probeRoot 'logs'
New-Item -ItemType Directory -Force -Path $probeData, $probeLogs | Out-Null
Get-ChildItem -LiteralPath (Join-Path $grayRoot 'native/testdata') -File | Copy-Item -Destination $probeData
Copy-Item -LiteralPath (Join-Path $grayRoot 'rime/gray_predict.lua') -Destination $probeData
Copy-Item -LiteralPath (Join-Path $grayRoot 'rime/gray_spelling.lua') -Destination $probeData
Copy-Item -LiteralPath (Join-Path $grayRoot 'rime/gray_learning.lua') -Destination $probeData
# A synthetic bucket makes the pool sizes and the native tail independently testable.
$poolFixture = for ($i = 0; $i -lt 150; $i++) {
    "灰$([char](0x4e00 + $i))`tshi jan`t$([int](5000 - $i))"
}
[IO.File]::AppendAllLines((Join-Path $probeData 'gray_probe.dict.yaml'), [string[]]$poolFixture, (New-Object Text.UTF8Encoding($false)))
$probePipe = 'gray-ime-probe-' + $probeId
$helperOut = Join-Path $probeLogs 'helper.stdout.txt'
$helperErr = Join-Path $probeLogs 'helper.stderr.txt'
$helper = Start-Process -FilePath (Join-Path $grayRoot 'build/gray-assist.exe') -ArgumentList @('--demo', '--pipe', $probePipe) -WindowStyle Hidden -PassThru -RedirectStandardOutput $helperOut -RedirectStandardError $helperErr
try {
    $ready = $false
    for ($attempt = 0; $attempt -lt 50; $attempt++) {
        if ($helper.HasExited) { throw ('辅助进程退出：' + (Get-Content -LiteralPath $helperErr -Raw)) }
        if ((Test-Path -LiteralPath $helperOut) -and (Get-Item -LiteralPath $helperOut).Length -gt 0) { $ready = $true; break }
        Start-Sleep -Milliseconds 100
    }
    if (-not $ready) { throw '辅助进程启动超时' }
    & (Join-Path $grayRoot 'build/gray-rime-probe.exe') $probePipe $probeData $probeLogs | Tee-Object -FilePath (Join-Path $probeRoot 'report.jsonl')
    if ($LASTEXITCODE -ne 0) { throw ('原生验证失败，日志目录：' + $probeLogs) }
    Write-Output ('原生验证完成，合成数据保存在：' + $probeRoot)
} finally {
    # 仅结束本脚本启动的辅助进程，不操作用户现有输入法或其他服务。
    if (-not $helper.HasExited) { Stop-Process -Id $helper.Id }
    $helper.Dispose()
}
