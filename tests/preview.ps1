# Use the vendor local preview build with the host's WASI SDK 27 compiler.
param([string]$WasiSdk = $env:FM1_WASI_SDK)
$ErrorActionPreference = 'Stop'
if ($IsWindows) {
    & "$PSScriptRoot/Build-Web.ps1" -WasiSdk $WasiSdk -LocalPreview
    exit
}
if (!$WasiSdk) { throw 'Set FM1_WASI_SDK to WASI SDK 27.' }
# The release script names clang.exe and uses Win32 extended-length paths.
$script = [IO.File]::ReadAllText("$PSScriptRoot/Build-Web.ps1")
$script = $script.Replace('bin/clang.exe','bin/clang').Replace('-LiteralPath $scanPath','-LiteralPath $WasiSdk')
$script = $script.Replace('$PSScriptRoot', '$vendorDirectory')
$vendorDirectory = $PSScriptRoot
& ([scriptblock]::Create($script)) -WasiSdk $WasiSdk -LocalPreview
