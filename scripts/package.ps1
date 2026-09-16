[CmdletBinding()]
param(
    [string]$Version = '0.1.0',
    [string]$BuildDirectory = (Join-Path $PSScriptRoot '..\build'),
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '..\dist')
)

$ErrorActionPreference = 'Stop'

if ($Version -notmatch '^\d+\.\d+\.\d+([-.][0-9A-Za-z.-]+)?$') {
    throw "Invalid package version: $Version"
}

$repositoryRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$buildRoot = (Resolve-Path -LiteralPath $BuildDirectory).Path
$driverSource = Join-Path $buildRoot 'picobatterybridge'
$manifestSource = Join-Path $driverSource 'driver.vrdrivermanifest'
$dllSource = Join-Path $driverSource 'bin\win64\driver_picobatterybridge.dll'
if (-not (Test-Path -LiteralPath $manifestSource -PathType Leaf) -or
    -not (Test-Path -LiteralPath $dllSource -PathType Leaf)) {
    throw "Release driver files are missing from $driverSource. Build Release first."
}

$outputRoot = [System.IO.Path]::GetFullPath($OutputDirectory).
    TrimEnd([System.IO.Path]::DirectorySeparatorChar)
if ([string]::IsNullOrWhiteSpace($outputRoot) -or
    [string]::Equals(
        $outputRoot,
        [System.IO.Path]::GetPathRoot($outputRoot),
        [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Unsafe output directory: $outputRoot"
}

$packageName = "PicoBatteryBridge-v$Version"
$stagingRoot = Join-Path $outputRoot $packageName
$zipPath = Join-Path $outputRoot "$packageName.zip"

New-Item -ItemType Directory -Path $outputRoot -Force | Out-Null
if (Test-Path -LiteralPath $stagingRoot) {
    Remove-Item -LiteralPath $stagingRoot -Recurse -Force
}
if (Test-Path -LiteralPath $zipPath -PathType Leaf) {
    Remove-Item -LiteralPath $zipPath -Force
}

$packagedDriver = Join-Path $stagingRoot 'driver\picobatterybridge'
$packagedScripts = Join-Path $stagingRoot 'scripts'
New-Item -ItemType Directory -Path (Join-Path $packagedDriver 'bin\win64') -Force |
    Out-Null
New-Item -ItemType Directory -Path $packagedScripts -Force | Out-Null

Copy-Item -LiteralPath $manifestSource -Destination $packagedDriver -Force
Copy-Item -LiteralPath $dllSource `
    -Destination (Join-Path $packagedDriver 'bin\win64') -Force
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'scripts\install.ps1') `
    -Destination $packagedScripts -Force
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'scripts\uninstall.ps1') `
    -Destination $packagedScripts -Force
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'packaging\Install.cmd') `
    -Destination $stagingRoot -Force
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'packaging\Uninstall.cmd') `
    -Destination $stagingRoot -Force
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'README.md') `
    -Destination $stagingRoot -Force
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'README.zh-CN.md') `
    -Destination $stagingRoot -Force
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'LICENSE') `
    -Destination $stagingRoot -Force

Compress-Archive -LiteralPath $stagingRoot -DestinationPath $zipPath `
    -CompressionLevel Optimal

$zipHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash
Write-Host "Created $zipPath"
Write-Host "SHA256 $zipHash"
