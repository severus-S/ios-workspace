$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'dev-env.ps1')
. (Join-Path $PSScriptRoot 'local-ai-env.ps1')
foreach ($script in @('fetch-native.py','fetch-frontend.py','fetch-rime-ice.py','fetch-local-ai.py')) {
    & python (Join-Path $PSScriptRoot $script)
    if ($LASTEXITCODE -ne 0) { throw "依赖准备失败：$script" }
}
foreach ($program in @('gray-assist','gray-fixture','gray-dict','gray-rank-bench')) {
    & go build -o (Join-Path $grayRoot "build/$program.exe") "./cmd/$program"
    if ($LASTEXITCODE -ne 0) { throw "辅助程序构建失败：$program" }
}
foreach ($script in @('build-boost.cmd','build-native.cmd','build-frontend.cmd','build-settings.cmd','build-profile.cmd','build-launcher.cmd','build-frontend-probe.cmd')) {
    & (Join-Path $PSScriptRoot $script)
    if ($LASTEXITCODE -ne 0) { throw "原生构建失败：$script" }
}
& (Join-Path $PSScriptRoot 'package.ps1')
