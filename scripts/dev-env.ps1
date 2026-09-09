$ErrorActionPreference = 'Stop'
$grayRoot = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $grayRoot
foreach ($grayDirectory in @('work/gocache', 'work/gomodcache', 'work/gopath', 'work/gotmp', 'build')) {
    New-Item -ItemType Directory -Force -Path (Join-Path $grayRoot $grayDirectory) | Out-Null
}
# 将下载缓存隔离为独立模块，避免 go mod tidy 把上游示例当成本项目源码。
$grayWorkModule = Join-Path $grayRoot 'work/go.mod'
if (-not (Test-Path -LiteralPath $grayWorkModule)) {
    [IO.File]::WriteAllText($grayWorkModule, "module grayime-work`n`ngo 1.25.0`n", (New-Object Text.UTF8Encoding($false)))
}
# 构建缓存留在项目目录，避免受限环境写入全局用户目录。
$env:GOCACHE = Join-Path $grayRoot 'work/gocache'
$env:GOMODCACHE = Join-Path $grayRoot 'work/gomodcache'
$env:GOPATH = Join-Path $grayRoot 'work/gopath'
$env:GOTMPDIR = Join-Path $grayRoot 'work/gotmp'
$env:GOTOOLCHAIN = 'local'
$env:PYTHONIOENCODING = 'utf-8'
