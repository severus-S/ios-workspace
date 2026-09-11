function Update-GrayHelper {
    param(
        [Parameter(Mandatory=$true)][string]$InstallBase,
        [Parameter(Mandatory=$true)][string]$InstallTarget,
        [Parameter(Mandatory=$true)][string]$DataDirectory,
        [Parameter(Mandatory=$true)][string]$PipeName
    )
    $helperBase = [IO.Path]::GetFullPath($InstallBase).TrimEnd('\')
    $helperTarget = [IO.Path]::GetFullPath($InstallTarget).TrimEnd('\')
    $helperVersion = [version][IO.Path]::GetFileName($helperTarget)
    $helperProgram = Join-Path $helperTarget 'gray-assist.exe'
    if ([IO.Path]::GetDirectoryName($helperTarget) -ne $helperBase -or -not (Test-Path -LiteralPath $helperProgram)) { throw '无效的辅助进程安装目录' }
    $helperPipePattern = '(?:^|\s)--pipe\s+"?' + [regex]::Escape($PipeName) + '"?(?=\s|$)'
    $helperRetired = @()
    foreach ($helperCandidate in @(Get-CimInstance Win32_Process -Filter "Name='gray-assist.exe'")) {
        if (-not $helperCandidate.ExecutablePath -or $helperCandidate.CommandLine -notmatch $helperPipePattern) { continue }
        $helperPath = [IO.Path]::GetFullPath($helperCandidate.ExecutablePath)
        $helperDirectory = [IO.Path]::GetDirectoryName($helperPath)
        $helperOldVersion = $null
        # 只处理同一安装根目录、同一用户管道中的旧版本，不碰其他安装或隔离实例。
        if ([IO.Path]::GetFileName($helperPath) -ne 'gray-assist.exe' -or [IO.Path]::GetDirectoryName($helperDirectory) -ne $helperBase) { continue }
        if (-not [version]::TryParse([IO.Path]::GetFileName($helperDirectory),[ref]$helperOldVersion) -or $helperOldVersion -ge $helperVersion) { continue }
        $helperProcess = [Diagnostics.Process]::GetProcessById($helperCandidate.ProcessId)
        try {
            # 终止前重新核对路径和创建时间，避免进程退出后 PID 被复用。
            if ($helperProcess.MainModule.FileName -ne $helperPath -or [Math]::Abs(($helperProcess.StartTime.ToUniversalTime() - $helperCandidate.CreationDate.ToUniversalTime()).TotalMilliseconds) -ge 1) { throw '旧辅助进程身份已经变化' }
            $helperProcess.Kill()
            if (-not $helperProcess.WaitForExit(4000)) { throw '旧辅助进程未退出' }
            $helperRetired += $helperCandidate.ProcessId
        } finally { $helperProcess.Dispose() }
    }
    if ($helperRetired.Count) {
        # 文件安装成功后再启动新后台，让仍在运行的设置窗口通过原管道自动重连。
        $helperArguments = '--data-dir "' + $DataDirectory + '" --pipe "' + $PipeName + '"'
        Start-Process -FilePath $helperProgram -ArgumentList $helperArguments -WindowStyle Hidden | Out-Null
    }
    return $helperRetired
}

function Set-GrayLegacyLaunchers {
    param([string]$InstallBase,[string]$InstallTarget,[string]$Redirector)
    $legacyBase=[IO.Path]::GetFullPath($InstallBase).TrimEnd('\')
    $legacyTarget=[IO.Path]::GetFullPath($InstallTarget).TrimEnd('\')
    if ([IO.Path]::GetDirectoryName($legacyTarget) -ne $legacyBase) { throw '旧入口安装目录无效' }
    $legacyVersion=[version][IO.Path]::GetFileName($legacyTarget)
    $legacyHash=(Get-FileHash -LiteralPath $Redirector).Hash
    foreach ($legacyDirectory in @(Get-ChildItem -LiteralPath $legacyBase -Directory)) {
        $legacyOldVersion=$null
        if ($legacyDirectory.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
        if (-not [version]::TryParse($legacyDirectory.Name,[ref]$legacyOldVersion) -or $legacyOldVersion -ge $legacyVersion) { continue }
        $legacyManifestPath=Join-Path $legacyDirectory.FullName 'manifest.json'
        if (-not (Test-Path -LiteralPath $legacyManifestPath)) { continue }
        $legacyManifest=Get-Content -LiteralPath $legacyManifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($legacyManifest.product -ne 'Gray-IME' -or $legacyManifest.version -ne $legacyDirectory.Name) { continue }
        $legacyMarkerPath=Join-Path $legacyDirectory.FullName 'redirected-entrypoints.json'
        $legacyKnown=@{}
        if (Test-Path -LiteralPath $legacyMarkerPath) {
            $legacySaved=Get-Content -LiteralPath $legacyMarkerPath -Raw -Encoding UTF8 | ConvertFrom-Json
            foreach ($legacyProperty in $legacySaved.PSObject.Properties) { $legacyKnown[$legacyProperty.Name]=$legacyProperty.Value }
        }
        foreach ($legacyName in @('GrayIMEServer.exe','GrayIMEDeployer.exe','gray-settings.exe')) {
            $legacyEntry=@($legacyManifest.files | Where-Object { $_.name -eq $legacyName })
            if ($legacyEntry.Count -ne 1) { continue }
            $legacyPath=[IO.Path]::GetFullPath((Join-Path $legacyDirectory.FullName $legacyName))
            $legacyBackup=[IO.Path]::ChangeExtension($legacyPath,'.legacy.exe')
            # 移动前确认两个最终绝对路径仍在此版本目录中。
            if ([IO.Path]::GetDirectoryName($legacyPath) -ne $legacyDirectory.FullName -or [IO.Path]::GetDirectoryName($legacyBackup) -ne $legacyDirectory.FullName) { throw '旧入口路径超出安装目录' }
            foreach ($legacyFile in @($legacyPath,$legacyBackup)) {
                if ((Test-Path -LiteralPath $legacyFile) -and ((Get-Item -LiteralPath $legacyFile).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw '旧入口不能是重解析点' }
            }
            $legacyCurrent=if (Test-Path -LiteralPath $legacyPath) { (Get-FileHash -LiteralPath $legacyPath).Hash } else { '' }
            if ($legacyCurrent -eq $legacyHash) { continue }
            if (-not (Test-Path -LiteralPath $legacyBackup)) {
                if ($legacyCurrent -ne $legacyEntry[0].sha256) { throw "旧版本程序已变化，未覆盖：$legacyPath" }
                Move-Item -LiteralPath $legacyPath -Destination $legacyBackup
            } else {
                if ((Get-FileHash -LiteralPath $legacyBackup).Hash -ne $legacyEntry[0].sha256 -or ($legacyCurrent -and $legacyCurrent -ne $legacyKnown[$legacyName])) { throw "旧入口备份无法确认：$legacyPath" }
            }
            try { Copy-Item -LiteralPath $Redirector -Destination $legacyPath -Force }
            catch { if (-not (Test-Path -LiteralPath $legacyPath)) { Copy-Item -LiteralPath $legacyBackup -Destination $legacyPath }; throw }
            $legacyKnown[$legacyName]=$legacyHash
            $legacyKnown | ConvertTo-Json | Set-Content -LiteralPath $legacyMarkerPath -Encoding utf8
        }
    }
}
