# Downloads the pinned Legendary release into tools/legendary/.
#
# Legendary (https://github.com/legendary-gl/legendary, GPLv3) is the open-
# source Epic Games Store client Vortex runs for Epic sign-in, installs,
# updates and imports. It is run as a separate process and never linked; see
# ui/legendary_runner.h. The exe is kept out of git -- this script fetches the
# exact build Vortex was tested with and refuses anything whose SHA-256 does
# not match.
#
# Usage:  powershell -ExecutionPolicy Bypass -File scripts\fetch_legendary.ps1 [-Force]
#
# To move to a new Legendary release: change $Version and $Sha256 below (the
# release page lists each asset's sha256), run with -Force, rebuild, and
# update kPinnedVersion in ui/legendary_runner.h.

param([switch]$Force)

$ErrorActionPreference = 'Stop'

$Version = '0.21.1'
$Asset   = 'legendary_windows_x64.exe'
$Sha256  = '6be77857dc0a6dd33ea7442ce8b5291944ec6da53757f81ca95b57ce794baf5b'
$Repo    = 'legendary-gl/legendary'

$root = Split-Path -Parent $PSScriptRoot
$dest = Join-Path $root 'tools\legendary'
$exe  = Join-Path $dest 'legendary.exe'

New-Item -ItemType Directory -Force $dest | Out-Null

function Get-Sha256([string]$path) {
    (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash.ToLowerInvariant()
}

if ((Test-Path $exe) -and -not $Force) {
    if ((Get-Sha256 $exe) -eq $Sha256) {
        Write-Host "Legendary $Version already present and verified: $exe"
        exit 0
    }
    Write-Host "legendary.exe is present but is not the pinned $Version build -- replacing it"
}

$url = "https://github.com/$Repo/releases/download/$Version/$Asset"
$tmp = "$exe.download"
Write-Host "Downloading $url"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
Invoke-WebRequest -Uri $url -OutFile $tmp -UseBasicParsing

$actual = Get-Sha256 $tmp
if ($actual -ne $Sha256) {
    Remove-Item -LiteralPath $tmp -Force
    throw "SHA-256 mismatch for $Asset`n  expected $Sha256`n  got      $actual"
}
Move-Item -LiteralPath $tmp -Destination $exe -Force

# The licence travels with the binary (GPLv3 section 4/6).
$licenseUrl = "https://raw.githubusercontent.com/$Repo/$Version/LICENSE"
Invoke-WebRequest -Uri $licenseUrl -OutFile (Join-Path $dest 'LICENSE') -UseBasicParsing

@"
Legendary $Version -- https://github.com/$Repo
Release: https://github.com/$Repo/releases/tag/$Version
Source:  https://github.com/$Repo/tree/$Version
Asset:   $Asset
sha256:  $Sha256

Legendary is free software under the GNU General Public License v3 (see
LICENSE). Vortex runs it as a separate program and does not link it. Its
complete source for this exact version is at the Source link above.
Fetched by scripts/fetch_legendary.ps1.
"@ | Set-Content -Encoding utf8 (Join-Path $dest 'VERSION.txt')

Write-Host "Legendary $Version installed to $dest (sha256 verified)"
