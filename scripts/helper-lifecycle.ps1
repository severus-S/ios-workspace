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
