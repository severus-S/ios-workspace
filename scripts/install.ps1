param([switch]$Machine, [switch]$Uninstall, [string]$ResultFile, [switch]$Desktop)
$ErrorActionPreference = 'Stop'
$installSource = $PSScriptRoot
$installManifest = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $installSource 'manifest.json') | ConvertFrom-Json
if ($installManifest.product -ne 'Gray-IME' -or $installManifest.version -notmatch '^\d+\.\d+\.\d+$') { throw '无效的 Gray-IME 安装包' }
$installBase = [IO.Path]::GetFullPath((Join-Path $env:ProgramFiles 'Gray-IME'))
$installTarget = [IO.Path]::GetFullPath((Join-Path $installBase $installManifest.version))
$uninstallKey = 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Gray-IME'
$isAdministrator = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

function Assert-Package([string]$Directory) {
    $prefix = [IO.Path]::GetFullPath($Directory).TrimEnd('\') + '\'
    foreach ($entry in $installManifest.files) {
        $file = [IO.Path]::GetFullPath((Join-Path $Directory $entry.name))
        if (-not $file.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) { throw '安装文件超出指定目录' }
        if ((Get-Item -LiteralPath $file).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw '安装文件不能是重解析点' }
        if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $entry.sha256) { throw "文件校验失败：$($entry.name)" }
    }
}
function Invoke-Registration([bool]$Remove) {
    foreach ($entry in @(@('SysWOW64','grayime.dll'), @('System32','grayimex64.dll'))) {
        $arguments = '/s ' + $(if ($Remove) { '/u ' } else { '' }) + '"' + (Join-Path $installTarget $entry[1]) + '"'
        $process = Start-Process -FilePath (Join-Path $env:SystemRoot ($entry[0] + '\regsvr32.exe')) -ArgumentList $arguments -WindowStyle Hidden -PassThru -Wait
        if ($process.ExitCode -ne 0) { throw "输入法注册操作失败：$($entry[1])，退出码 $($process.ExitCode)" }
    }
}
function Assert-InstallTarget {
    # 删除前验证规范化后的绝对路径、安装标识及重解析点，始终保留用户词库和设置。
    if ([IO.Path]::GetDirectoryName($installTarget) -ne $installBase -or [IO.Path]::GetFileName($installTarget) -ne $installManifest.version) { throw '安装目录校验失败' }
    foreach ($directory in @($installBase,$installTarget)) {
        if (Test-Path -LiteralPath $directory) {
            if ((Get-Item -LiteralPath $directory).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw '安装目录不能是重解析点' }
        }
    }
    if (Test-Path -LiteralPath $installTarget) {
        $existing = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $installTarget 'manifest.json') | ConvertFrom-Json
        if ($existing.product -ne 'Gray-IME' -or $existing.version -ne $installManifest.version) { throw '目标目录不属于此版本 Gray-IME' }
    }
}

if ($Machine) {
    if (-not $isAdministrator) { throw '注册 Windows 输入法需要管理员权限' }
    try {
        Assert-InstallTarget
        if ($Uninstall) {
            Invoke-Registration $true
            Remove-Item -LiteralPath $uninstallKey -Recurse -Force -ErrorAction SilentlyContinue
            if (Test-Path -LiteralPath $installTarget) { Remove-Item -LiteralPath $installTarget -Recurse -Force }
        } else {
            Assert-Package $installSource
            New-Item -ItemType Directory -Path $installTarget -Force | Out-Null
            # 仅复制清单中的文件，避免把构建目录或测试数据安装到系统目录。
            foreach ($entry in $installManifest.files) {
                $destination = Join-Path $installTarget $entry.name
                if ((Test-Path -LiteralPath $destination) -and (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -eq $entry.sha256) { continue }
                New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
                Copy-Item -LiteralPath (Join-Path $installSource $entry.name) -Destination $destination -Force
            }
            Copy-Item -LiteralPath (Join-Path $installSource 'manifest.json') -Destination $installTarget -Force
            Assert-Package $installTarget
            Invoke-Registration $false
            New-Item -Path $uninstallKey -Force | Out-Null
            $uninstallCommand = 'powershell.exe -NoProfile -ExecutionPolicy Bypass -File "' + (Join-Path $installTarget 'install.ps1') + '" -Uninstall'
            foreach ($pair in @{DisplayName='Gray-IME'; DisplayVersion=$installManifest.version; InstallLocation=$installTarget; UninstallString=$uninstallCommand; DisplayIcon=(Join-Path $installTarget 'gray-settings.exe')}.GetEnumerator()) {
                New-ItemProperty -Path $uninstallKey -Name $pair.Key -Value $pair.Value -PropertyType String -Force | Out-Null
            }
            New-ItemProperty -Path $uninstallKey -Name NoModify -Value 1 -PropertyType DWord -Force | Out-Null
            New-ItemProperty -Path $uninstallKey -Name NoRepair -Value 1 -PropertyType DWord -Force | Out-Null
            . (Join-Path $installSource 'helper-lifecycle.ps1')
            Set-GrayLegacyLaunchers -InstallBase $installBase -InstallTarget $installTarget -Redirector (Join-Path $installTarget 'gray-launch-current.exe')
        }
        if ($ResultFile) { @{ok=$true; directory=$installTarget} | ConvertTo-Json | Set-Content -LiteralPath $ResultFile -Encoding utf8 }
        exit 0
    } catch {
        if ($ResultFile) { @{ok=$false; error=$_.Exception.Message} | ConvertTo-Json | Set-Content -LiteralPath $ResultFile -Encoding utf8 }
        Write-Error $_
        exit 1
    }
}

if ($isAdministrator) { throw '请以当前用户身份运行 install.cmd，程序会在注册阶段单独请求管理员权限。' }
Assert-Package $installSource
# 整个用户阶段由桌面启动，防止安装工具的 MSIX 虚拟目录与实际输入环境分离。
if (-not $Desktop) {
    $desktopArguments = @('--wait', (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'), '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $installSource 'install.ps1'), '-Desktop')
    if ($Uninstall) { $desktopArguments += '-Uninstall' }
    $desktopProcess = Start-Process -FilePath (Join-Path $installSource 'gray-desktop.exe') -ArgumentList (($desktopArguments | ForEach-Object { '"' + $_ + '"' }) -join ' ') -WindowStyle Hidden -PassThru -Wait
    if ($desktopProcess.ExitCode -ne 0) { throw "桌面安装失败，退出码：$($desktopProcess.ExitCode)" }
    Write-Output 'Gray-IME 安装操作已完成。'
    exit 0
}
$shortcutDirectory = Join-Path ([Environment]::GetFolderPath('Programs')) 'Gray-IME'
if ($Uninstall) {
    & (Join-Path $installTarget 'gray-profile.exe') --disable
    if ($LASTEXITCODE -ne 0) { throw '停用当前用户的输入法失败' }
    foreach ($process in Get-CimInstance Win32_Process -Filter "Name='GrayIMEServer.exe' OR Name='gray-assist.exe' OR Name='gray-settings.exe'") {
        if ($process.ExecutablePath -and [IO.Path]::GetDirectoryName($process.ExecutablePath) -eq $installTarget) { Stop-Process -Id $process.ProcessId -Force }
    }
} else {
    $before = & (Join-Path $installSource 'gray-profile.exe') --inspect | ConvertFrom-Json
}
$resultPath = Join-Path ([IO.Path]::GetTempPath()) ('gray-ime-install-' + [Guid]::NewGuid().ToString('N') + '.json')
$elevatedArguments = '-NoProfile -ExecutionPolicy Bypass -File "' + (Join-Path $installSource 'install.ps1') + '" -Machine -ResultFile "' + $resultPath + '"' + $(if ($Uninstall) { ' -Uninstall' } else { '' })
Write-Output 'Windows 将请求管理员权限，用于注册或卸载 Gray-IME 输入法。'
$elevated = Start-Process -FilePath (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -Verb RunAs -ArgumentList $elevatedArguments -WindowStyle Hidden -PassThru -Wait
if (-not (Test-Path -LiteralPath $resultPath)) { throw '注册阶段未返回结果，安装尚未完成' }
$result = Get-Content -Raw -Encoding UTF8 -LiteralPath $resultPath | ConvertFrom-Json
Remove-Item -LiteralPath $resultPath -Force
if (-not $result.ok -or $elevated.ExitCode -ne 0) { throw "注册阶段失败：$($result.error)" }
if ($Uninstall) {
    foreach ($name in @('Gray-IME 设置.lnk','启动 Gray-IME.lnk')) { Remove-Item -LiteralPath (Join-Path $shortcutDirectory $name) -Force -ErrorAction SilentlyContinue }
    Write-Output 'Gray-IME 已卸载，个人词库、模型与设置仍保留在 AppData\Roaming\Gray-IME。'
} else {
    . (Join-Path $installSource 'helper-lifecycle.ps1')
    $installUserSID = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
    $retiredHelpers = @(Update-GrayHelper -InstallBase $installBase -InstallTarget $installTarget -DataDirectory (Join-Path ([Environment]::GetFolderPath('ApplicationData')) 'Gray-IME') -PipeName ('gray-ime-assist-' + $installUserSID))
    if ($retiredHelpers.Count) { Write-Output '已切换到本次安装版本的辅助进程。' }
    $afterText = & (Join-Path $installTarget 'gray-profile.exe') --enable
    if ($LASTEXITCODE -ne 0) { throw '系统注册完成，但为当前用户启用输入法失败' }
    $after = $afterText | ConvertFrom-Json
    if (-not $after.enumerated_enabled) { throw '当前用户已启用，但系统仍将该输入法列为停用，安装尚未完成' }
    if ($before.default_clsid -and $after.default_clsid -ne $before.default_clsid) { throw '默认输入法发生变化，请检查 Windows 语言设置' }
    New-Item -ItemType Directory -Path $shortcutDirectory -Force | Out-Null
    $shell = New-Object -ComObject WScript.Shell
    foreach ($pair in @{'Gray-IME 设置.lnk'='gray-settings.exe'; '启动 Gray-IME.lnk'='GrayIMEServer.exe'}.GetEnumerator()) {
        $shortcut = $shell.CreateShortcut((Join-Path $shortcutDirectory $pair.Key))
        $shortcut.TargetPath = Join-Path $installTarget $pair.Value
        $shortcut.WorkingDirectory = $installTarget
        $shortcut.Save()
    }
    Start-Process -FilePath (Join-Path $installTarget 'GrayIMEServer.exe') -WindowStyle Hidden | Out-Null
    Write-Output "Gray-IME 已安装到 $installTarget。使用 Win+空格选择 Gray-IME；开始菜单可打开设置。"
    Write-Output $afterText
}
