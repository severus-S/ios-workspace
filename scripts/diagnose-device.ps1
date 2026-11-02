<# Read-only USB/Apple driver diagnosis. Does not print device serial numbers or change drivers. #>
[CmdletBinding()] param()
$ErrorActionPreference = 'Stop'
$apple = @(Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -match 'VID_05AC' })
$devices = foreach ($device in $apple) {
    $props = @(Get-PnpDeviceProperty -InstanceId $device.InstanceId -ErrorAction SilentlyContinue)
    $driver = $props | Where-Object KeyName -eq DEVPKEY_Device_DriverInfPath
    $service = $props | Where-Object KeyName -eq DEVPKEY_Device_Service
    $problem = $props | Where-Object KeyName -eq DEVPKEY_Device_ProblemCode
    [pscustomobject]@{
        Name = $device.FriendlyName
        Class = $device.Class
        Status = $device.Status
        Hardware = ($device.InstanceId -split '\\')[0..1] -join '\'
        DriverInf = $driver.Data
        Service = $service.Data
        ProblemCode = $problem.Data
    }
}
$services = @(Get-Service | Where-Object { $_.Name -match 'Apple|Bonjour' -or $_.DisplayName -match 'Apple|Bonjour' } | Select-Object Name,@{n='Status';e={[string]$_.Status}})
$drivers = @(Get-CimInstance Win32_PnPSignedDriver | Where-Object { $_.DeviceName -match 'iPhone|Apple Mobile|Apple USB' } | Select-Object DeviceName,DriverVersion,DriverProviderName,InfName)
[ordered]@{CheckedAt=(Get-Date -Format o);UsbDevices=@($devices);Services=$services;Drivers=$drivers} | ConvertTo-Json -Depth 5
Write-Host 'USB enumeration is not proof of pairing, installation, or Wi-Fi discovery.'
