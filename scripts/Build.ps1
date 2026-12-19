[CmdletBinding()]
param([ValidateSet('x86','x64','arm64')][string[]]$Architecture=@('x86','x64','arm64'),[switch]$Verify,[switch]$Screenshots,[switch]$VerifyUpgrade)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$toolDir=Join-Path $root '.tools'
$sdk=Join-Path $toolDir 'sdk'
$inno=Join-Path $toolDir 'inno\ISCC.exe'
$upx=Get-ChildItem (Join-Path $toolDir 'upx') -Filter upx.exe -Recurse | Select-Object -First 1
if (!$upx -or !(Test-Path $inno)) { throw 'UPX and Inno Setup must be in .tools.' }
$version=[regex]::Match((Get-Content -Raw (Join-Path $root 'native\app.h')),'(?m)^#define APP_VERSION L"(\d+\.\d+)"').Groups[1].Value
if (!$version) { throw 'The public version must use MAJOR.MINOR.' }
$screens=@('playback','recording','shortcuts','settings','about','tray-dark','tray-light')
$docs=Join-Path $root 'docs'
$shots=Join-Path $docs 'screenshots'
$metadata=Join-Path $docs 'release.js'
if ($VerifyUpgrade) {
    if ($Screenshots -or $Verify) { throw 'Use -VerifyUpgrade by itself.' }
    if ($env:PROCESSOR_ARCHITECTURE -ne 'AMD64') { throw 'The isolated upgrade test requires an x64 Windows host.' }
    $Architecture=@('x64')
} elseif ($Screenshots) {
    if ($Verify) { throw 'Use -Screenshots and -Verify separately.' }
    $Architecture=@(if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') {'arm64'} elseif ($env:PROCESSOR_ARCHITECTURE -eq 'AMD64') {'x64'} else {'x86'})
} elseif (!$Verify) {
    $current=Test-Path -LiteralPath $metadata -PathType Leaf
    if ($current) { $current=(Get-Content -Raw -LiteralPath $metadata).Trim() -eq "window.audioSwitcherRelease = '$version';" }
    foreach ($shot in $screens) { if (!(Test-Path -LiteralPath (Join-Path $shots "$shot.png") -PathType Leaf)) { $current=$false } }
    if (!$current) { throw 'Refresh the release screenshots before packaging: .\scripts\Build.ps1 -Screenshots' }
}
$output=(New-Item -ItemType Directory -Force (Join-Path $root "dist\$version")).FullName
$stage=(New-Item -ItemType Directory (Join-Path $toolDir ('build-c-' + [Guid]::NewGuid().ToString('N')))).FullName
$allow=@{x86='x86os';x64='x64os';arm64='arm64'}
Push-Location $stage
try {
    & (Join-Path $PSScriptRoot 'New-Icons.ps1') -Output $stage
    $manifest=(Get-Content -Raw (Join-Path $root 'native\app.manifest')).Replace('version="1.1.0.0"',"version=`"$version.0.0`"")
    $resource=(Get-Content -Raw (Join-Path $root 'native\resource.rc')).Replace('1,1,0,0',($version.Replace('.',',')+',0,0')).Replace('"1.1"',('"' + $version + '"'))
    [IO.File]::WriteAllText((Join-Path $stage 'app.manifest'),$manifest)
    [IO.File]::WriteAllText((Join-Path $stage 'app.rc'),$resource)
    $buildTime=[DateTime]::UtcNow
    $buildInfo=@(
        '#define BUILD_YEAR_W L"' + $buildTime.Year + '"'
        '#define BUILD_DATE_W L"' + $buildTime.ToString('yyyy-MM-dd',[Globalization.CultureInfo]::InvariantCulture) + '"'
    ) -join "`n"
    [IO.File]::WriteAllText((Join-Path $stage 'build_info.h'),"$buildInfo`n")
    & (Join-Path $sdk 'bin\rc.exe') /nologo /foapp.res app.rc
    if ($LASTEXITCODE) { throw 'Resource build failed.' }
    foreach ($arch in $Architecture) {
        $msvc=Join-Path $toolDir "msvc\$arch"
        $compiler=Join-Path $msvc 'bin\cl.exe'
        if (!(Test-Path $compiler)) { throw "Local compiler missing for $arch. Run Initialize-Msvc.ps1." }
        $env:LIB="$msvc\lib;$sdk\lib\um\$arch;$sdk\lib\ucrt\$arch"
        $env:INCLUDE="$msvc\include;$sdk\include\ucrt;$sdk\include\um;$sdk\include\shared"
        $sources=Get-ChildItem -LiteralPath (Join-Path $root 'native') -Filter '*.c' | Select-Object -ExpandProperty FullName
        $binary=Join-Path $stage "Audio-Switcher-ng-$arch.exe"
        $defines=@()
        $subsystem='/SUBSYSTEM:WINDOWS'
        if ($Screenshots) {
            $sources=@($sources | Where-Object { (Split-Path -Leaf $_) -ne 'main.c' })
            $sources+=Join-Path $PSScriptRoot 'Screenshot.c'
            $subsystem='/SUBSYSTEM:CONSOLE'
        }
        if ($Verify) { $defines += '/DAUDIO_SWITCHER_VERIFY' }
        & $compiler /nologo /std:c17 /utf-8 /O1 /GL /MT /W4 /D_WIN32_WINNT=0x0A00 @defines "/FI$stage\build_info.h" @sources /link /LTCG $subsystem /MANIFEST:NO "/OUT:$binary" app.res user32.lib gdi32.lib shell32.lib advapi32.lib ole32.lib propsys.lib uuid.lib comctl32.lib dwmapi.lib winhttp.lib bcrypt.lib
        if ($LASTEXITCODE) { throw "C build failed for $arch." }
        if ($VerifyUpgrade) {
            & (Join-Path $PSScriptRoot 'Test-SilentUpgrade.ps1') -Root $root -Stage $stage -Compiler $compiler -CurrentBinary $binary -Inno $inno -ResourceCompiler (Join-Path $sdk 'bin\rc.exe') -Version $version
            continue
        }
        if ($Screenshots) {
            & $binary
            if ($LASTEXITCODE) { throw 'Screenshot rendering failed.' }
            foreach ($shot in $screens) {
                $image=[Drawing.Image]::FromFile((Join-Path $stage "$shot.bmp"))
                try { $image.Save((Join-Path $stage "$shot.png"),[Drawing.Imaging.ImageFormat]::Png) }
                finally { $image.Dispose() }
            }
            New-Item -ItemType Directory -Force $shots | Out-Null
            foreach ($shot in $screens) { Copy-Item -LiteralPath (Join-Path $stage "$shot.png") -Destination $shots -Force }
            [IO.File]::WriteAllText($metadata, "window.audioSwitcherRelease = '$version';`n")
            continue
        }
        if ($Verify) {
            if ($arch -ne 'arm64' -or $env:PROCESSOR_ARCHITECTURE -eq 'ARM64') {
                $test=Start-Process -FilePath $binary -ArgumentList '--verify' -WindowStyle Normal -PassThru
                try {
                    if (!$test.WaitForExit(8000) -or $test.ExitCode -ne 0) { throw "Responsiveness check failed for $arch." }
                    Write-Host "Audio worker delay: UI responsiveness passed for $arch."
                } finally {
                    if (!$test.HasExited) { $test.Kill(); $test.WaitForExit() }
                }
            }
            continue
        }
        & $upx.FullName --best --ultra-brute $binary
        if ($LASTEXITCODE) { throw "UPX failed for $arch." }
        & $upx.FullName -t $binary
        if ($LASTEXITCODE) { throw "UPX verification failed for $arch." }
        $setup=Join-Path $stage "Audio-Switcher-ng-setup-$arch.exe"
        for($attempt=0;$attempt -lt 3;$attempt++) {
            & $inno "/DAppVersion=$version" "/DAppBinary=$binary" "/DAppIcon=$stage\setup.ico" "/DAppArch=$arch" "/DAllowed=$($allow[$arch])" "/O$stage" (Join-Path $root 'installer\setup.iss')
            if (!$LASTEXITCODE) { break }
            Start-Sleep -Seconds 2
        }
        if ($LASTEXITCODE) { throw "Inno Setup failed for $arch." }
        [IO.File]::Move($setup,(Join-Path $output (Split-Path -Leaf $setup)),$true)
    }
} finally {
    Pop-Location
    if ((Resolve-Path -LiteralPath $stage).Path -eq $stage -and (Split-Path -Parent $stage) -eq $toolDir) {
        Remove-Item -LiteralPath $stage -Recurse -Force
    }
}
