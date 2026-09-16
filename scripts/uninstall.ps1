[CmdletBinding()]
param(
    [string]$InstallRoot = (Join-Path $env:LOCALAPPDATA 'PicoBatteryBridge')
)

$ErrorActionPreference = 'Stop'

if (Get-Process -Name 'vrserver' -ErrorAction SilentlyContinue) {
    throw 'SteamVR is running. Exit SteamVR before uninstalling PicoBatteryBridge.'
}

$resolvedRoot = [System.IO.Path]::GetFullPath($InstallRoot).
    TrimEnd([System.IO.Path]::DirectorySeparatorChar)
if (-not [string]::Equals(
        (Split-Path -Leaf $resolvedRoot),
        'PicoBatteryBridge',
        [System.StringComparison]::OrdinalIgnoreCase) -or
    [string]::Equals(
        $resolvedRoot,
        [System.IO.Path]::GetPathRoot($resolvedRoot),
        [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing to remove an unsafe install root: $resolvedRoot"
}
$destination = Join-Path $resolvedRoot 'picobatterybridge'
$destinationFullPath = [System.IO.Path]::GetFullPath($destination)

$openVrPathsFile = Join-Path $env:LOCALAPPDATA 'openvr\openvrpaths.vrpath'
if (Test-Path -LiteralPath $openVrPathsFile -PathType Leaf) {
    $openVrPaths = Get-Content -LiteralPath $openVrPathsFile -Raw |
        ConvertFrom-Json
    $runtimePath = @($openVrPaths.runtime)[0]
    if (-not [string]::IsNullOrWhiteSpace($runtimePath)) {
        $vrPathReg = Join-Path $runtimePath 'bin\win64\vrpathreg.exe'
        if (Test-Path -LiteralPath $vrPathReg -PathType Leaf) {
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
                    throw "Failed to unregister PicoBatteryBridge at $registeredPath"
                }
            }
        }
    }
}

if (Test-Path -LiteralPath $resolvedRoot) {
    Remove-Item -LiteralPath $resolvedRoot -Recurse -Force
    Write-Host "Removed $resolvedRoot"
}

Write-Host 'PicoBatteryBridge uninstalled.'
