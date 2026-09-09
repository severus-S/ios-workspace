$ErrorActionPreference = 'Stop'
$grayRoot = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $grayRoot
foreach ($grayDirectory in @('work/gocache', 'work/gomodcache', 'work/gopath', 'work/gotmp', 'build')) {
    New-Item -ItemType Directory -Force -Path (Join-Path $grayRoot $grayDirectory) | Out-Null
}
# 构建缓存留在项目目录，避免受限环境写入全局用户目录。
$env:GOCACHE = Join-Path $grayRoot 'work/gocache'
$env:GOMODCACHE = Join-Path $grayRoot 'work/gomodcache'
$env:GOPATH = Join-Path $grayRoot 'work/gopath'
$env:GOTMPDIR = Join-Path $grayRoot 'work/gotmp'
$env:GOTOOLCHAIN = 'local'
$env:PYTHONIOENCODING = 'utf-8'
