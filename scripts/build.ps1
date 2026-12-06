. (Join-Path $PSScriptRoot 'dev-env.ps1')
. (Join-Path $PSScriptRoot 'local-ai-env.ps1')
python scripts/fetch-native.py
if ($LASTEXITCODE -ne 0) { throw '原生依赖准备失败' }
go build -o build/gray-assist.exe ./cmd/gray-assist
if ($LASTEXITCODE -ne 0) { throw '辅助进程构建失败' }
& scripts/build-native.cmd
if ($LASTEXITCODE -ne 0) { throw '原生验证程序构建失败' }
