# Windows PowerShell 5.1 or PowerShell 7. These tasks never open a serial port.
[CmdletBinding()]
param(
    [ValidateSet('Check','Setup','Build','Verify','FlashTool')]
    [string]$Task = 'Check',
    [switch]$Download,
    [switch]$China,
    [string]$Cache = "$env:LOCALAPPDATA\MiaoHardware\tools",
    [string]$InstallRoot = 'C:\MiaoIDF',
    [string]$ActivationScript,
    [string]$OfflineArchive,
    [string]$WorkRoot,
    [string]$ImageDir
)
$ErrorActionPreference = 'Stop'

function Get-MiaoTool {
    param([string]$Asset, [string]$Sha256)
    $file = Join-Path $Cache ($Asset.Split('/')[-1])
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) {
        if (!$Download) { throw "Missing cache file $file. Use -Download for the official download." }
        [void][IO.Directory]::CreateDirectory($Cache)
        $part = "$file.$([guid]::NewGuid().ToString('N')).part"
        $ProgressPreference = 'SilentlyContinue'
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        $hosts = @('dl.espressif.com','dl.espressif.cn')
        if ($China) { [array]::Reverse($hosts) }
        foreach ($server in $hosts) {
            try {
                Invoke-WebRequest -UseBasicParsing -Uri "https://$server/github_assets/espressif/$Asset" -OutFile $part -TimeoutSec 480
                break
            } catch {
                if ($server -eq $hosts[-1]) { throw }
                Write-Warning "$server unavailable. Trying the other Espressif endpoint."
            }
        }
        if ((Get-FileHash -LiteralPath $part -Algorithm SHA256).Hash -ne $Sha256) { throw 'Unexpected download digest.' }
        Move-Item -LiteralPath $part -Destination $file
    }
    if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $Sha256) { throw "Invalid tool hash: $file" }
    return (Resolve-Path -LiteralPath $file).Path
}

function Find-MiaoProfile {
    foreach ($dir in @("$InstallRoot\tools",$env:IDF_TOOLS_PATH,'C:\Espressif\tools')) {
        if (!$dir) { continue }
        $json = Join-Path $dir 'eim_idf.json'
        if (Test-Path -LiteralPath $json -PathType Leaf) {
            $installs = (Get-Content -LiteralPath $json -Raw -Encoding UTF8 | ConvertFrom-Json).idfInstalled
            foreach ($row in $installs) {
                if ($row.name -eq 'v5.5.3' -and $row.activationScript -and
                    (Test-Path -LiteralPath $row.activationScript -PathType Leaf)) {
                    return $row.activationScript
                }
            }
        }
        $profileFile = Join-Path $dir 'Microsoft.v5.5.3.PowerShell_profile.ps1'
        if (Test-Path -LiteralPath $profileFile -PathType Leaf) { return $profileFile }
    }
}

if ($Task -eq 'FlashTool') {
    $destination = Join-Path $Cache 'esptool-4.10.0'
    $exe = Join-Path $destination 'esptool.exe'
    $expected = '1b914336f5ef6e31ec9eaedb8c3b94db62c288551f145e60a05a06f7c81f1882'
    if (!(Test-Path -LiteralPath $exe -PathType Leaf)) {
        $archive = Get-MiaoTool 'esptool/releases/download/v4.10.0/esptool-v4.10.0-windows-amd64.zip' 'a63f65f1bf87543165e19c9fded5f1d6ffbe08a65a1c4decfe194d83ab7ea472'
        $dir = [IO.Directory]::CreateDirectory($destination)
        $part = Join-Path $dir.FullName ([guid]::NewGuid().ToString('N') + '.part')
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $zip = [IO.Compression.ZipFile]::OpenRead($archive)
        try {
            $entry = $zip.GetEntry('esptool-windows-amd64/esptool.exe')
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $part)
        } finally { $zip.Dispose() }
        if ((Get-FileHash -LiteralPath $part -Algorithm SHA256).Hash -ne $expected) { throw 'Invalid esptool download.' }
        Move-Item -LiteralPath $part -Destination $exe
    }
    if ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $expected) { throw 'Invalid cached esptool.' }
    (Resolve-Path -LiteralPath $exe).Path
    return
}

if ($Task -eq 'Setup') {
    # Probe in a child process. A broken profile must not pollute the installer environment.
    $shell = (Get-Process -Id $PID).Path
    $probe = @('-NoProfile','-File',$PSCommandPath,'-Task','Check','-InstallRoot',$InstallRoot)
    if ($ActivationScript) { $probe += @('-ActivationScript',$ActivationScript) }
    & $shell @probe
    if ($LASTEXITCODE -eq 0) { return }
    if (!$Download -and !$OfflineArchive) { throw 'Review the installation steps first. Use -Download or -OfflineArchive.' }
    if ($ActivationScript) { throw 'The supplied activation script failed. Review it before installing a new environment.' }
    if ($InstallRoot -notmatch '^[A-Za-z]:\\[a-zA-Z0-9_\\-]+$') { throw 'Choose a short local installation path without spaces.' }
    $eim = Get-MiaoTool 'idf-im-ui/releases/download/v0.23.4/eim-cli-windows-x64.exe' '9e64ca9903ff0480cc3a6a121e001012f063e42025c9d02de489a5f6b0a7f65c'
    $install = @('--esp-idf-json-path',"$InstallRoot\tools",'install','-p',$InstallRoot,'--do-not-track','true')
    if ($OfflineArchive) {
        $install += @('--use-local-archive',(Resolve-Path -LiteralPath $OfflineArchive).Path)
    } else {
        $install += @('-i','v5.5.3','-t','esp32s3','-a','true','--skip-components-download','true')
        if ($China) { $install += @('--idf-mirror','https://git.espressif.com.cn','--mirror','https://dl.espressif.cn/github_assets') }
    }
    & $eim @install
    if ($LASTEXITCODE -ne 0) { throw 'ESP-IDF installation failed. Check the first error before retrying.' }
    $env:IDF_PATH = $null
    $env:IDF_PYTHON_ENV_PATH = $null
}

if (!$ActivationScript -and !$env:IDF_PATH) { $ActivationScript = Find-MiaoProfile }
if ($ActivationScript) {
    $resolved = (Resolve-Path -LiteralPath $ActivationScript).Path
    . $resolved
}
if (!$env:IDF_PATH) { throw 'ESP-IDF v5.5.3 missing. See docs/build.md.' }
if ($env:IDF_PYTHON_ENV_PATH) {
    $python = Join-Path $env:IDF_PYTHON_ENV_PATH 'Scripts\python.exe'
} else {
    $python = (Get-Command python.exe -ErrorAction Stop).Source
}
$command = @('check')
if ($Task -eq 'Build') {
    $command = @('build')
    if ($WorkRoot) { $command += @('--work-root',$WorkRoot) }
    if ($China) { $command += '--china' }
}
if ($Task -eq 'Verify') {
    if (!$ImageDir) { throw 'Supply -ImageDir pointing to this build.' }
    $command = @('verify',$ImageDir)
}
& $python "$PSScriptRoot\tools\firmware.py" @command
if ($LASTEXITCODE -ne 0) { throw "Task $Task failed. Check the Python interpreter and the first error above." }
