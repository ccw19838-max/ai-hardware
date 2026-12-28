# Write the three validated images directly. Without -Write, return before USB.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ImageDir,
    [string]$Python,
    [ValidatePattern('^COM[1-9][0-9]*$')][string]$Port,
    [string]$EspTool,
    [ValidateSet('Miao-V1.3-N16R8')][string]$ConfirmedBoard,
    [switch]$Download,
    [switch]$China,
    [switch]$Write
)
$ErrorActionPreference = 'Stop'
if (!$Python) {
    if ($env:IDF_PYTHON_ENV_PATH) { $Python = Join-Path $env:IDF_PYTHON_ENV_PATH 'Scripts\python.exe' }
    else { $Python = (Get-Command python.exe -ErrorAction Stop).Source }
}
$ImageDir = (Resolve-Path -LiteralPath $ImageDir).Path
$check = @('verify',$ImageDir)
if ($Write) { $check += '--for-device' }
& $Python "$PSScriptRoot/firmware.py" @check
if ($LASTEXITCODE -ne 0) { throw 'Local firmware validation failed.' }
if (!$Write) {
    Write-Output 'Image checks OK. Dry run: no serial port opened.'
    return
}
if (!$Port -or $ConfirmedBoard -ne 'Miao-V1.3-N16R8') {
    throw 'Writing requires the identified -Port and -ConfirmedBoard Miao-V1.3-N16R8.'
}
if (!$EspTool) {
    $EspTool = & "$PSScriptRoot/../wish.ps1" -Task FlashTool -Download:$Download -China:$China
}
$EspTool = (Resolve-Path -LiteralPath $EspTool).Path
$command = @('--write','--board',$ConfirmedBoard,'--image',$ImageDir,'--port',$Port.ToUpperInvariant(),'--esptool',$EspTool)
& $Python -u "$PSScriptRoot/installer.py" @command
if ($LASTEXITCODE -ne 0) { throw 'Installation stopped. Check the last stage. Do not start another write automatically.' }
