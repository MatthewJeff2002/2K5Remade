<#
.SYNOPSIS
    Put the DirectX Agility SDK's D3D12Core.dll into a game tree's D3D12\ folder.

.DESCRIPTION
    The Direct3D 12 runtime a player has is the one their Windows build shipped
    with, not the one their graphics card was tested against: a stale
    D3D12Core refuses work a new card's driver would take (root signatures on
    RDNA 4, reported on a Radeon RX 9070).  The game therefore carries its own
    copy and asks SDL to build the device from it
    (gx_agility_sdk_version in external/xboxrecomp/src/kernel/gx/gx_sdl.c).

    The version number is read out of the DLL at run time, so dropping a newer
    D3D12Core.dll in here is all an update takes.  With the folder missing the
    game uses the Windows runtime exactly as it did before, so this is never
    required for the game to start.

    The redistributable is not in the repository.  It lives beside the other
    redists in E:\2K5Remade-local\agility\<version>\<arch>, and comes from the
    Microsoft.Direct3D.D3D12 NuGet package:

        Invoke-WebRequest https://www.nuget.org/api/v2/package/Microsoft.Direct3D.D3D12/1.620.2 -OutFile agility.zip
        Expand-Archive agility.zip -DestinationPath agility
        # build\native\bin\<arch>\D3D12Core.dll  (+ d3d12SDKLayers.dll, debug only)

    Microsoft's "distributable files.txt" in that package allows D3D12Core.dll
    and d3d12SDKLayers.dll to be redistributed.  Only D3D12Core.dll ships:
    Microsoft asks that the debug layer be kept out of what players install,
    so -WithDebugLayer is for local runs with RECOMP_GPU_DEBUG=1.

.PARAMETER Destination
    The game tree (the folder holding NFL2K5.exe).  D3D12\ is made inside it.

.PARAMETER Source
    The staged redist folder for one architecture.

.PARAMETER WithDebugLayer
    Also copy d3d12SDKLayers.dll.  Local debugging only; never for a release.
#>
param(
    [Parameter(Mandatory = $true)][string]$Destination,
    [string]$Source = 'E:\2K5Remade-local\agility\1.620.2\x64',
    [switch]$WithDebugLayer
)

$ErrorActionPreference = 'Stop'

$core = Join-Path $Source 'D3D12Core.dll'
if (-not (Test-Path -LiteralPath $core -PathType Leaf)) {
    throw "D3D12Core.dll is not in $Source (see the comment at the top of this script for how to fetch it)."
}
if (-not (Test-Path -LiteralPath $Destination -PathType Container)) {
    throw "No such game tree: $Destination"
}

$d3d12 = Join-Path $Destination 'D3D12'
New-Item -ItemType Directory -Force -Path $d3d12 | Out-Null
Copy-Item -LiteralPath $core -Destination $d3d12 -Force
if ($WithDebugLayer) {
    $layers = Join-Path $Source 'd3d12SDKLayers.dll'
    if (Test-Path -LiteralPath $layers -PathType Leaf) {
        Copy-Item -LiteralPath $layers -Destination $d3d12 -Force
    } else {
        Write-Warning "d3d12SDKLayers.dll is not in $Source; the debug layer will fall back to the Windows one."
    }
}

Get-ChildItem -LiteralPath $d3d12 -File |
    Select-Object Name, Length, @{ n = 'Version'; e = { $_.VersionInfo.FileVersion } }
