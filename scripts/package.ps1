param([string]$Version)
$ErrorActionPreference = 'Stop'
$packageRoot = Split-Path -Parent $PSScriptRoot
if (-not $Version) { $Version = (Get-Content -Raw -LiteralPath (Join-Path $packageRoot 'VERSION')).Trim() }
$packageDirectory = Join-Path $packageRoot "release/Gray-IME-$Version"
New-Item -ItemType Directory -Force -Path $packageDirectory | Out-Null
foreach ($name in @('GrayIMEServer.exe', 'GrayIMEDeployer.exe', 'grayime.dll', 'grayimex64.dll', 'rime.dll', 'WinSparkle.dll')) {
    Copy-Item -LiteralPath (Join-Path $packageRoot "work/weasel/output/$name") -Destination $packageDirectory -Force
}
foreach ($name in @('gray-assist.exe', 'gray-settings.exe', 'gray-profile.exe', 'gray-dict.exe', 'gray-launch-current.exe', 'gray-desktop.exe', 'gray-rank-bench.exe')) {
    Copy-Item -LiteralPath (Join-Path $packageRoot "build/$name") -Destination $packageDirectory -Force
}
Copy-Item -LiteralPath (Join-Path $packageRoot 'work/local-ai') -Destination $packageDirectory -Recurse -Force
foreach ($name in @('install.ps1','install.cmd','helper-lifecycle.ps1')) { Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $packageDirectory -Force }
# Windows PowerShell 5.1 依赖 BOM 正确读取中文安装提示。
$installerPath = Join-Path $packageDirectory 'install.ps1'
[IO.File]::WriteAllText($installerPath,[IO.File]::ReadAllText($installerPath),(New-Object Text.UTF8Encoding($true)))
$helperLifecyclePath = Join-Path $packageDirectory 'helper-lifecycle.ps1'
[IO.File]::WriteAllText($helperLifecyclePath,[IO.File]::ReadAllText($helperLifecyclePath),(New-Object Text.UTF8Encoding($true)))
Copy-Item -LiteralPath (Join-Path $packageRoot 'docs/INSTALL.md') -Destination (Join-Path $packageDirectory '安装说明.md') -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'docs/LOCAL-AI.md') -Destination (Join-Path $packageDirectory '本地AI.md') -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'docs/LEXICONS.md') -Destination (Join-Path $packageDirectory '词库说明.md') -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'docs/THIRD-PARTY.md') -Destination $packageDirectory -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'LICENSE') -Destination $packageDirectory -Force
$dataDirectory = Join-Path $packageDirectory 'data'
New-Item -ItemType Directory -Force -Path $dataDirectory | Out-Null
$iceDirectory = Join-Path $packageRoot 'work/rime-ice'
Get-ChildItem -LiteralPath $iceDirectory -File | Where-Object { $_.Extension -eq '.yaml' -or $_.Name -eq 'custom_phrase.txt' } | Copy-Item -Destination $dataDirectory -Force
foreach ($name in @('cn_dicts', 'en_dicts', 'lua', 'opencc')) {
    $destination = Join-Path $dataDirectory $name
    New-Item -ItemType Directory -Force -Path $destination | Out-Null
    Get-ChildItem -LiteralPath (Join-Path $iceDirectory $name) | Copy-Item -Destination $destination -Recurse -Force
}
Get-ChildItem -LiteralPath (Join-Path $packageRoot 'rime/profiles') -File | Copy-Item -Destination $dataDirectory -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'rime/gray_predict.lua') -Destination (Join-Path $dataDirectory 'lua/gray_predict.lua') -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'rime/gray_spelling.lua') -Destination (Join-Path $dataDirectory 'lua/gray_spelling.lua') -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'rime/gray_learning.lua') -Destination (Join-Path $dataDirectory 'lua/gray_learning.lua') -Force
& python (Join-Path $PSScriptRoot 'prepare-rime.py') $dataDirectory
if ($LASTEXITCODE -ne 0) { throw '可选语法方案生成失败' }
$licensesDirectory = Join-Path $packageDirectory 'licenses'
New-Item -ItemType Directory -Force -Path $licensesDirectory | Out-Null
Copy-Item -LiteralPath (Join-Path $iceDirectory 'LICENSE') -Destination (Join-Path $licensesDirectory 'rime-ice-GPL-3.0.txt') -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'work/weasel/LICENSE.txt') -Destination (Join-Path $licensesDirectory 'weasel-GPL-3.0.txt') -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'work/upstream/boost_1_84_0/LICENSE_1_0.txt') -Destination (Join-Path $licensesDirectory 'boost.txt') -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'work/gomodcache/gopkg.in/yaml.v3@v3.0.1/LICENSE') -Destination (Join-Path $licensesDirectory 'go-yaml-v3.txt') -Force
Copy-Item -LiteralPath (Join-Path $packageRoot 'work/gomodcache/github.com/yalue/onnxruntime_go@v1.25.0/LICENSE') -Destination (Join-Path $licensesDirectory 'onnxruntime-go.txt') -Force
$modelFiles = @(Get-ChildItem -LiteralPath $packageDirectory -Recurse -File -Filter '*.gram')
if ($modelFiles.Count) { throw '默认安装包不得包含万象模型，请移除旧模型后重新打包' }
$manifest = @{product='Gray-IME'; version=$Version; built_at=(Get-Date).ToUniversalTime().ToString('o'); upstream=(Get-Content -Raw -LiteralPath (Join-Path $packageRoot 'native/frontend-lock.json') | ConvertFrom-Json); files=@()}
$manifest.files = @(Get-ChildItem -LiteralPath $packageDirectory -Recurse -File | Where-Object { $_.FullName -ne (Join-Path $packageDirectory 'manifest.json') } | Sort-Object FullName | ForEach-Object { @{name=$_.FullName.Substring($packageDirectory.Length+1).Replace('\','/'); sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()} })
$manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $packageDirectory 'manifest.json') -Encoding utf8
Write-Output $packageDirectory
