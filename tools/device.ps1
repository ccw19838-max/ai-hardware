# A validated Miao V1.3 image and explicit USB target are required. Default = offline check.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ImageDir,
    [string]$Python,
    [ValidatePattern('^COM[1-9][0-9]*$')][string]$Port,
    [string]$EspTool,
    [ValidateSet('Miao-V1.3-N16R8')][string]$ConfirmedBoard,
    [switch]$Write
)
$ErrorActionPreference = 'Stop'
if (!$Python) {
    if ($env:IDF_PYTHON_ENV_PATH) { $Python = Join-Path $env:IDF_PYTHON_ENV_PATH 'Scripts\python.exe' }
    else { $Python = (Get-Command python.exe -ErrorAction Stop).Source }
}
function Test-WishImage([string]$Directory) {
    $verifyArgs = @('verify',$Directory)
    if ($Write) { $verifyArgs += '--for-device' }
    & $Python "$PSScriptRoot/firmware.py" @verifyArgs | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Local firmware validation failed.' }
    return @('0x0',(Join-Path $Directory 'bootloader/bootloader.bin'),
             '0x8000',(Join-Path $Directory 'partition_table/partition-table.bin'),
             '0x10000',(Join-Path $Directory 'miao_app.bin'))
}
$ImageDir = (Resolve-Path -LiteralPath $ImageDir).Path
$parts = Test-WishImage -Directory $ImageDir
if (!$Write) {
    Write-Output 'Image checks OK. Dry run: no serial port opened.'
    return
}
if (!$Port -or !$EspTool -or $ConfirmedBoard -ne 'Miao-V1.3-N16R8') {
    throw 'Writing requires the identified -Port, -EspTool and -ConfirmedBoard Miao-V1.3-N16R8.'
}
$EspTool = (Resolve-Path -LiteralPath $EspTool).Path
if ((Get-FileHash -LiteralPath $EspTool -Algorithm SHA256).Hash -ne
    '1b914336f5ef6e31ec9eaedb8c3b94db62c288551f145e60a05a06f7c81f1882') {
    throw 'Use the verified Windows x64 esptool 4.10.0 returned by wish.ps1 -Task FlashTool.'
}

function Get-WishUsbIdentity {
    if ([IO.Ports.SerialPort]::GetPortNames() -notcontains $Port) { throw "Port offline: $Port" }
    $usb = 'HKLM:\SYSTEM\CurrentControlSet\Enum\USB'
    $children = @(Get-ChildItem -LiteralPath "$usb\VID_303A&PID_1001&MI_00" | Where-Object {
        (Get-ItemProperty -LiteralPath "$($_.PSPath)\Device Parameters" -Name PortName -ErrorAction SilentlyContinue).PortName -eq $Port
    })
    if ($children.Count -ne 1) { throw 'Expected a unique native USB Serial/JTAG target.' }
    $container = (Get-ItemProperty -LiteralPath $children[0].PSPath -Name ContainerID).ContainerID
    $parent = @(Get-ChildItem -LiteralPath "$usb\VID_303A&PID_1001" | Where-Object {
        (Get-ItemProperty -LiteralPath $_.PSPath -Name ContainerID -ErrorAction SilentlyContinue).ContainerID -eq $container
    })
    if (!$container -or $parent.Count -ne 1 -or $parent[0].PSChildName -notmatch '^([0-9a-f]{2}:){5}[0-9a-f]{2}$') {
        throw 'Ambiguous USB identity. Do not write.'
    }
    return $parent[0].PSChildName
}

function Invoke-WishSerial {
    param([string[]]$Operation, [string]$After = 'no_reset')
    if ((Get-WishUsbIdentity) -ne $target) { throw 'Target changed. Stopping.' }
    $log = & $EspTool --chip esp32s3 --port $Port --baud 921600 --connect-attempts 4 --after $After @Operation 2>&1
    $result = $LASTEXITCODE
    $text = $log -join [Environment]::NewLine
    if ($result -ne 0 -or $text -notmatch [regex]::Escape($target)) {
        $tail = ($log | Select-Object -Last 3) -join ' '
        $tail = $tail -replace '([0-9a-f]{2}:){5}[0-9a-f]{2}', '[redacted]'
        throw "Failed during $($Operation[0]). $tail"
    }
    return $text
}

$target = Get-WishUsbIdentity
$chip = Invoke-WishSerial -Operation @('flash_id')
if ($chip -notmatch 'Chip is ESP32-S3' -or $chip -notmatch 'Embedded PSRAM 8MB' -or
    $chip -notmatch 'Detected flash size: 16MB' -or $chip -notmatch 'Flash type set in eFuse: quad') {
    throw 'Hardware differs from the tested N16R8 module. No write attempted.'
}
$security = Invoke-WishSerial -Operation @('get_security_info')
if ($security -notmatch 'Secure Boot:\s+Disabled' -or $security -notmatch 'Flash Encryption:\s+Disabled' -or
    $security -notmatch 'Flags:\s+0x0+\s') { throw 'Unknown or protected device. No write attempted.' }

# Back up on this computer, outside the checkout. Avoid one long USB transfer.
$root = Join-Path $env:LOCALAPPDATA ('MiaoHardware/backups/' + [guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($root)
$backup = Join-Path $root 'before-16MB.private.bin'
Write-Output "Private local backup: $backup"
$stream = [IO.File]::Open($backup,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write)
try {
    for ($i=0; $i -lt 8; $i++) {
        $chunk = Join-Path $root "part-$i.private.bin"
        Write-Output "Backing up part $($i+1) of 8"
        $null = Invoke-WishSerial -Operation @('read_flash','--no-progress',"$($i*2097152)",'2097152',$chunk)
        $bytes = [IO.File]::ReadAllBytes($chunk)
        if ($bytes.Length -ne 2097152) { throw 'Short read. No write attempted.' }
        $stream.Write($bytes,0,$bytes.Length)
    }
} finally { $stream.Dispose() }
$keep = @('--flash_mode','keep','--flash_freq','keep','--flash_size','keep')
$verify = Invoke-WishSerial -Operation (@('verify_flash') + $keep + @('0x0',$backup))
if ($verify -notmatch 'digest matched') { throw 'Could not verify the backup. No write attempted.' }
(Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash | Set-Content -LiteralPath "$backup.sha256" -Encoding ASCII
$parts = Test-WishImage -Directory $ImageDir
Write-Output 'Verified backup. Writing bootloader, partition table and app. Keep the USB cable attached.'
$null = Invoke-WishSerial -Operation (@('write_flash') + $keep + $parts)
$verify = Invoke-WishSerial -Operation (@('verify_flash') + $keep + $parts) -After hard_reset
if ([regex]::Matches($verify,'digest matched').Count -ne 3) { throw 'Incomplete flash verification. Keep the backup.' }
Write-Output 'Three segments verified and reset requested. Check the actual display, touch and sound.'
