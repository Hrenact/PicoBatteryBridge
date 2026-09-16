[CmdletBinding()]
param(
    [string]$DriverSource = (Join-Path $PSScriptRoot '..\build\picobatterybridge'),
    [string]$InstallRoot = (Join-Path $env:LOCALAPPDATA 'PicoBatteryBridge')
)

$ErrorActionPreference = 'Stop'

if (Get-Process -Name 'vrserver' -ErrorAction SilentlyContinue) {
    throw 'SteamVR is running. Exit SteamVR before installing or updating PicoBatteryBridge.'
}

$sourcePath = (Resolve-Path -LiteralPath $DriverSource).Path
$manifestPath = Join-Path $sourcePath 'driver.vrdrivermanifest'
$driverDllPath = Join-Path $sourcePath 'bin\win64\driver_picobatterybridge.dll'
if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf) -or
    -not (Test-Path -LiteralPath $driverDllPath -PathType Leaf)) {
    throw "The driver package is incomplete: $sourcePath"
}

$openVrPathsFile = Join-Path $env:LOCALAPPDATA 'openvr\openvrpaths.vrpath'
if (-not (Test-Path -LiteralPath $openVrPathsFile -PathType Leaf)) {
    throw "OpenVR path registry was not found: $openVrPathsFile"
}

$openVrPaths = Get-Content -LiteralPath $openVrPathsFile -Raw | ConvertFrom-Json
$runtimePath = @($openVrPaths.runtime)[0]
if ([string]::IsNullOrWhiteSpace($runtimePath)) {
    throw 'The SteamVR runtime path is missing from openvrpaths.vrpath.'
}

$vrPathReg = Join-Path $runtimePath 'bin\win64\vrpathreg.exe'
if (-not (Test-Path -LiteralPath $vrPathReg -PathType Leaf)) {
    throw "vrpathreg.exe was not found: $vrPathReg"
}

$installRootFullPath = [System.IO.Path]::GetFullPath($InstallRoot).
    TrimEnd([System.IO.Path]::DirectorySeparatorChar)
if (-not [string]::Equals(
        (Split-Path -Leaf $installRootFullPath),
        'PicoBatteryBridge',
        [System.StringComparison]::OrdinalIgnoreCase) -or
    [string]::Equals(
        $installRootFullPath,
        [System.IO.Path]::GetPathRoot($installRootFullPath),
        [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "InstallRoot must be a non-root directory named PicoBatteryBridge: $installRootFullPath"
}
$destination = Join-Path $installRootFullPath 'picobatterybridge'
$destinationFullPath = [System.IO.Path]::GetFullPath($destination)

$registeredPaths = @($openVrPaths.external_drivers | Where-Object {
    try {
        if ([string]::Equals(
                [System.IO.Path]::GetFullPath($_),
                $destinationFullPath,
                [System.StringComparison]::OrdinalIgnoreCase)) {
            return $true
        }
    } catch {
        return $false
    }

    $candidateManifest = Join-Path $_ 'driver.vrdrivermanifest'
    if (-not (Test-Path -LiteralPath $candidateManifest -PathType Leaf)) {
        return $false
    }
    try {
        $candidate = Get-Content -LiteralPath $candidateManifest -Raw |
            ConvertFrom-Json
        return $candidate.name -eq 'picobatterybridge'
    } catch {
        return $false
    }
} | Sort-Object -Unique)
foreach ($registeredPath in $registeredPaths) {
    & $vrPathReg removedriver $registeredPath
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to unregister the existing driver at $registeredPath"
    }
}

$legacyDestination = Join-Path $installRootFullPath 'driver'
$expectedLegacyDestination = [System.IO.Path]::GetFullPath(
    (Join-Path $installRootFullPath 'driver'))
$legacyDestinationFullPath = [System.IO.Path]::GetFullPath($legacyDestination)
if ((Test-Path -LiteralPath $legacyDestinationFullPath -PathType Container) -and
    [string]::Equals(
        $legacyDestinationFullPath,
        $expectedLegacyDestination,
        [System.StringComparison]::OrdinalIgnoreCase)) {
    Remove-Item -LiteralPath $legacyDestinationFullPath -Recurse -Force
}

if (Test-Path -LiteralPath $destination -PathType Container) {
    Remove-Item -LiteralPath $destination -Recurse -Force
}
New-Item -ItemType Directory -Path $destination -Force | Out-Null
Copy-Item -LiteralPath $manifestPath -Destination $destination -Force
New-Item -ItemType Directory -Path (Join-Path $destination 'bin\win64') -Force |
    Out-Null
Copy-Item -LiteralPath $driverDllPath `
    -Destination (Join-Path $destination 'bin\win64') -Force

& $vrPathReg adddriver $destination
if ($LASTEXITCODE -ne 0) {
    throw "Failed to register PicoBatteryBridge at $destination"
}

$verifiedRegistry = Get-Content -LiteralPath $openVrPathsFile -Raw |
    ConvertFrom-Json
$verifiedPaths = @($verifiedRegistry.external_drivers | Where-Object {
    [string]::Equals(
        [System.IO.Path]::GetFullPath($_),
        $destinationFullPath,
        [System.StringComparison]::OrdinalIgnoreCase)
})
if ($verifiedPaths.Count -ne 1) {
    throw "Expected exactly one registration at $destination; found $($verifiedPaths.Count)."
}

Write-Host "PicoBatteryBridge installed at $destination"
Write-Host 'Start SteamVR to load the driver.'
