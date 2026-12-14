$msysBash = "C:\devkitPro\msys2\usr\bin\bash.exe"

if (-not (Test-Path $msysBash)) {
    Write-Error "devkitPro MSYS2 not found at $msysBash. Install devkitPro first."
    exit 1
}

$pluginDir = (Resolve-Path $PSScriptRoot).Path -replace '\\', '/' -replace '^([A-Za-z]):', '/$1'
& $msysBash -lc "cd '$pluginDir' && ./build.sh"
exit $LASTEXITCODE
