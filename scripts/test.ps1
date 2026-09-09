. (Join-Path $PSScriptRoot 'dev-env.ps1')
go test ./cmd/... ./internal/...
if ($LASTEXITCODE -ne 0) { throw 'Go 回归测试失败' }
go vet ./cmd/... ./internal/...
if ($LASTEXITCODE -ne 0) { throw 'Go 静态检查失败' }
# 原生部分使用 build.ps1 生成的程序，并建立全新的隔离词库。
& (Join-Path $PSScriptRoot 'probe.ps1')
