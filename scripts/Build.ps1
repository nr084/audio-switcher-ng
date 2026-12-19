[CmdletBinding()]
param(
    [ValidateSet('x86','x64','arm64')]
    [string[]] $Architecture = @('x86','x64','arm64')
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    $toolDir = Join-Path $root '.tools'
    $env:RUSTUP_HOME = Join-Path $toolDir 'rustup'
    $env:CARGO_HOME = Join-Path $toolDir 'cargo'
    $env:CARGO_TARGET_DIR = Join-Path $toolDir 'build'
    $env:AUDIOSWITCHER_BUILD_YEAR = [DateTime]::UtcNow.Year.ToString()
    $rustup = Join-Path $env:CARGO_HOME 'bin\rustup.exe'
    $cargo = Join-Path $env:CARGO_HOME 'bin\cargo.exe'
    $upx = Get-ChildItem (Join-Path $toolDir 'upx') -Filter upx.exe -Recurse | Select-Object -First 1
    $inno = Join-Path $toolDir 'inno\ISCC.exe'
    if (!(Test-Path $rustup) -or !$upx -or !(Test-Path $inno)) {
        throw 'Rustup, UPX and ISCC.exe must be under .tools.'
    }
    & $rustup update stable
    if ($LASTEXITCODE) { throw 'Could not update stable Rust.' }
    $targets = @{ x86='i686-pc-windows-msvc'; x64='x86_64-pc-windows-msvc'; arm64='aarch64-pc-windows-msvc' }
    $allow = @{ x86='x86os'; x64='x64os'; arm64='arm64' }
    $version = [regex]::Match((Get-Content -Raw Cargo.toml), '(?m)^version = "([^"]+)"').Groups[1].Value
    $output = (New-Item -ItemType Directory -Force (Join-Path $root 'dist')).FullName
    foreach ($arch in $Architecture) {
        $target = $targets[$arch]
        & $rustup target add --toolchain stable $target
        if ($LASTEXITCODE) { throw "Could not install $target." }
        $msvc = Join-Path $toolDir "msvc\$arch"
        $sdk = Join-Path $toolDir 'sdk'
        $link = Join-Path $msvc 'bin\link.exe'
        if (!(Test-Path $link)) { throw "Local compiler missing for $arch. Run Initialize-Msvc.ps1." }
        $env:CC = Join-Path $msvc 'bin\cl.exe'
        $env:AR = Join-Path $msvc 'bin\lib.exe'
        $env:LIB = "$msvc\lib;$sdk\lib\um\$arch;$sdk\lib\ucrt\$arch"
        $env:INCLUDE = "$msvc\include;$sdk\include\ucrt;$sdk\include\um;$sdk\include\shared"
        $targetLinker = 'CARGO_TARGET_' + $target.ToUpperInvariant().Replace('-', '_') + '_LINKER'
        [Environment]::SetEnvironmentVariable($targetLinker, $link, 'Process')
        $cargoArgs = @('+stable','build','--release','--locked','--target',$target)
        & $cargo @cargoArgs
        if ($LASTEXITCODE) { throw "Rust build failed for $arch." }
        $portable = Join-Path $output "Audio-Switcher-ng-$arch.exe"
        $binary = Join-Path $env:CARGO_TARGET_DIR "$target\release\audio-switcher-ng.exe"
        $pack = Join-Path $output "Audio-Switcher-ng-$arch.pending.exe"
        try {
            Copy-Item -LiteralPath $binary -Destination $pack -Force
            $packOutput = & $upx.FullName --best --ultra-brute $pack 2>&1
            $packOutput | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -eq 0) {
                & $upx.FullName -t $pack
                if ($LASTEXITCODE) { throw "UPX verification failed for $arch." }
            } elseif ($arch -eq 'arm64' -and ($packOutput -join ' ') -match 'unsupported|UnknownExecutableFormat|NotPackable') {
                Write-Warning 'UPX does not support this ARM64 PE. Using the native executable.'
                Copy-Item -LiteralPath $binary -Destination $pack -Force
            } else { throw "UPX failed for $arch." }
            Move-Item -LiteralPath $pack -Destination $portable -Force
            $appIcon = Get-ChildItem (Join-Path $env:CARGO_TARGET_DIR "$target\release\build\audio-switcher-ng-*\out\app.ico") |
                Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
            if (!$appIcon) { throw "Missing application icon for $arch." }
            & $inno "/DAppVersion=$version" "/DAppBinary=$portable" "/DAppIcon=$($appIcon.FullName)" "/DAppArch=$arch" "/DAllowed=$($allow[$arch])" "/O$output" 'installer\setup.iss'
            if ($LASTEXITCODE) { throw "Inno Setup failed for $arch." }
        } finally {
            Remove-Item -LiteralPath $pack,([IO.Path]::ChangeExtension($pack, '.upx')) -ErrorAction SilentlyContinue
        }
    }
} finally {
    Pop-Location
}
