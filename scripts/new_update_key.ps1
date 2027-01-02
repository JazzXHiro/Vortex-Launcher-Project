<#
.SYNOPSIS
    Make the key that Vortex's updates are signed with. Run once, ever.

.DESCRIPTION
    An installed Vortex only accepts an update whose update.json is signed with
    this key. The private half goes to %USERPROFILE%\.vortex\update-signing.key,
    outside the repository; the public half goes into ui\update_key.h, which is
    committed and built into the launcher.

    BACK UP THE KEY FILE, somewhere that is not this PC. Without it no installed
    copy can ever be updated again: everyone would have to download and run a new
    installer by hand. Whoever has it can sign an update every copy will accept,
    so it is never committed, uploaded or sent to anyone.

    Run again with the key already there -- on a new PC, with the file restored
    from the backup -- it only writes ui\update_key.h from it. It never replaces
    a key.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\new_update_key.ps1
#>
[CmdletBinding()]
param(
    [string] $KeyPath    = (Join-Path $env:USERPROFILE '.vortex\update-signing.key'),
    [string] $HeaderPath
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Core

# Not a default above: Windows PowerShell leaves $PSScriptRoot empty there.
if (-not $HeaderPath) { $HeaderPath = Join-Path (Split-Path -Parent $PSScriptRoot) 'ui\update_key.h' }

$header  = [System.IO.File]::ReadAllText($HeaderPath)
$pattern = '(#define VORTEX_UPDATE_PUBLIC_KEY )"([0-9a-f]*)"'
$match   = [regex]::Match($header, $pattern)
if (-not $match.Success) { throw "No VORTEX_UPDATE_PUBLIC_KEY line in $HeaderPath" }
$inHeader = $match.Groups[2].Value

$isNew = -not (Test-Path $KeyPath)
if ($isNew) {
    if ($inHeader) {
        throw "ui\update_key.h already has a key, but its private half is not at $KeyPath.`nRestore that file from your backup. A new key would cut off every copy already installed."
    }
    $parameters = New-Object System.Security.Cryptography.CngKeyCreationParameters
    $parameters.ExportPolicy = [System.Security.Cryptography.CngExportPolicies]::AllowPlaintextExport
    # [NullString]: a plain $null arrives as '', which keeps the key in Windows' own
    # store under no name, and fails the next time.
    $key  = [System.Security.Cryptography.CngKey]::Create([System.Security.Cryptography.CngAlgorithm]::ECDsaP256, [NullString]::Value, $parameters)
    $blob = $key.Export([System.Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)

    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $KeyPath) | Out-Null
    [System.IO.File]::WriteAllText($KeyPath, [Convert]::ToBase64String($blob))
    # Readable by this account alone.
    & icacls.exe $KeyPath /inheritance:r /grant:r "$($env:USERDOMAIN)\$($env:USERNAME):F" | Out-Null
    if ($LASTEXITCODE -ne 0) { Write-Warning "Could not restrict who may read $KeyPath" }
} else {
    $blob = [Convert]::FromBase64String([System.IO.File]::ReadAllText($KeyPath).Trim())
    $key  = [System.Security.Cryptography.CngKey]::Import($blob, [System.Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)
}

# 8 bytes of header, then X and Y.
$public = ($key.Export([System.Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)[8..71] |
    ForEach-Object { $_.ToString('x2') }) -join ''

if ($inHeader -and $inHeader -ne $public) {
    throw "$KeyPath is not the key ui\update_key.h was made from. Nothing was changed."
}
if ($inHeader -ne $public) {
    $header = [regex]::Replace($header, $pattern, ('${1}"' + $public + '"'))
    [System.IO.File]::WriteAllText($HeaderPath, $header, (New-Object System.Text.UTF8Encoding($false)))
    Write-Host "Wrote the public key to $HeaderPath -- commit it, then rebuild Release."
} else {
    Write-Host 'ui\update_key.h already has this key.'
}

if ($isNew) {
    Write-Host ''
    Write-Host "The private key is at $KeyPath" -ForegroundColor Yellow
    Write-Host 'Back that file up now, off this PC. Losing it means no installed Vortex can update itself again.' -ForegroundColor Yellow
}
