param(
    [Parameter(Mandatory = $true)]
    [string]$X64Dll,
    [string]$X86Dll = "",
    [string]$OutputFile = "foo_discord_cover_rpc.fb2k-component"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $X64Dll)) {
    throw "x64 DLL not found: $X64Dll"
}

$staging = Join-Path $env:TEMP ("fb2k_pkg_" + [System.Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $staging | Out-Null

try {
    # foobar2000 v2 multi-architecture .fb2k-component layout:
    #   foo_discord_cover_rpc.dll       (32-bit x86, optional)
    #   x64/foo_discord_cover_rpc.dll   (64-bit x64)
    $x64Dir = Join-Path $staging "x64"
    New-Item -ItemType Directory -Path $x64Dir | Out-Null
    Copy-Item $X64Dll (Join-Path $x64Dir "foo_discord_cover_rpc.dll")

    if ($X86Dll -and (Test-Path $X86Dll)) {
        Copy-Item $X86Dll (Join-Path $staging "foo_discord_cover_rpc.dll")
    }

    if (Test-Path $OutputFile) {
        Remove-Item $OutputFile -Force
    }

    # Compress-Archive requires .zip extension first, then rename to .fb2k-component.
    $tmpZip = "$OutputFile.zip"
    if (Test-Path $tmpZip) { Remove-Item $tmpZip -Force }
    Compress-Archive -Path (Join-Path $staging "*") -DestinationPath $tmpZip -CompressionLevel Optimal
    Move-Item $tmpZip $OutputFile -Force

    Write-Host "Packaged component: $OutputFile"
} finally {
    Remove-Item $staging -Recurse -Force -ErrorAction SilentlyContinue
}
