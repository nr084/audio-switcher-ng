param(
    [Parameter(Mandatory)][string]$Root,
    [Parameter(Mandatory)][string]$Stage,
    [Parameter(Mandatory)][string]$Compiler,
    [Parameter(Mandatory)][string]$CurrentBinary,
    [Parameter(Mandatory)][string]$Inno,
    [Parameter(Mandatory)][string]$ResourceCompiler,
    [Parameter(Mandatory)][string]$Version
)
$ErrorActionPreference='Stop'
$token=[Guid]::NewGuid().ToString('N')
$product="nr084.AS.Test.$($token.Substring(0,12))"
$oldLabel="Audio-Switcher-ng Test $token"
$newLabel="Audio Switcher Test $token"
$programs=[Environment]::GetFolderPath('Programs')
$oldLink=Join-Path $programs "$oldLabel.lnk"
$newLink=Join-Path $programs "$newLabel.lnk"
$registration="HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\${product}_is1"
$installDir=Join-Path $Stage 'upgrade-install'
$previousDir=Join-Path $Stage 'previous'
$archive=Join-Path $Stage 'previous.zip'
$previousBinary=Join-Path $Stage 'previous.exe'
$installer=Join-Path $Stage 'Audio-Switcher-ng-setup-x64.exe'
$baselineLog=Join-Path $Stage 'verify-baseline.log'
$uninstaller=Join-Path $installDir 'unins000.exe'
$installed=Join-Path $installDir 'Audio-Switcher-ng.exe'
$mutex=$null
$update=$null
$flags=[regex]::Match((Get-Content -Raw (Join-Path $Root 'native\app.h')),'(?m)^#define SILENT_UPDATE_FLAGS L"([^"]+)"').Groups[1].Value
if (!$flags) { throw 'Could not read the app updater flags.' }

function Wait-Setup($process, [string]$label) {
    if (!$process.WaitForExit(45000)) {
        $process.Kill()
        $process.WaitForExit()
        throw "$label timed out."
    }
    if ($process.ExitCode) { throw "$label failed with exit code $($process.ExitCode)." }
}

function Build-Fixture([string]$packageVersion,[string]$binary,[string]$label,[string]$old) {
    & $Inno /Qp "/DProductId=$product" "/DUpgradeFixture=1" "/DStartLabel=$label" "/DPreviousStartLabel=$old" "/DAppVersion=$packageVersion" "/DAppBinary=$binary" "/DAppIcon=$Stage\setup.ico" '/DAppArch=x64' '/DAllowed=x64os' "/O$Stage" (Join-Path $Root 'installer\setup.iss')
    if ($LASTEXITCODE) { throw "Could not compile the $packageVersion upgrade fixture." }
}

try {
    git -C $Root archive --format=zip "--output=$archive" v1.1 native
    if ($LASTEXITCODE) { throw 'Could not read the original version 1.1 source.' }
    Expand-Archive -LiteralPath $archive -DestinationPath $previousDir
    Push-Location (Join-Path $previousDir 'native')
    try {
        Copy-Item -LiteralPath (Join-Path $Stage 'app.ico') -Destination .
        & $ResourceCompiler /nologo /foapp.res resource.rc
        if ($LASTEXITCODE) { throw 'Could not compile resources from v1.1.' }
        & $Compiler /nologo /std:c17 /utf-8 /O1 /GL /MT /W4 /D_WIN32_WINNT=0x0A00 "/FI$Stage\build_info.h" audio.c main.c update.c /link /LTCG /SUBSYSTEM:WINDOWS /MANIFEST:NO "/OUT:$previousBinary" app.res user32.lib gdi32.lib shell32.lib advapi32.lib ole32.lib propsys.lib uuid.lib comctl32.lib dwmapi.lib winhttp.lib bcrypt.lib
        if ($LASTEXITCODE) { throw 'Could not compile v1.1.' }
    } finally { Pop-Location }

    Build-Fixture '1.1' $previousBinary $oldLabel "Unused $token"
    $process=Start-Process -FilePath $installer -ArgumentList "/VERYSILENT /SUPPRESSMSGBOXES /SP- /NORESTART /CURRENTUSER /DIR=`"$installDir`" /LOG=`"$baselineLog`"" -WindowStyle Hidden -PassThru
    Wait-Setup $process 'Baseline setup'
    $baseline=Get-ItemProperty -LiteralPath $registration
    if ($baseline.DisplayVersion -ne '1.1' -or !(Test-Path -LiteralPath $oldLink) -or !(Test-Path -LiteralPath $installed)) {
        throw 'The baseline package did not install its version, executable, and Start-menu shortcut.'
    }
    if ((Get-FileHash -LiteralPath $installed).Hash -ne (Get-FileHash -LiteralPath $previousBinary).Hash) { throw 'Wrong baseline binary.' }
    $marker=Join-Path $installDir 'preserve.txt'
    [IO.File]::WriteAllText($marker,$token)

    Build-Fixture $Version $CurrentBinary $newLabel $oldLabel
    $mutex=[Threading.Mutex]::new($false,"Local\$product")
    $log=Join-Path $Stage 'verify-upgrade.log'
    $update=Start-Process -FilePath $installer -ArgumentList "$flags /CURRENTUSER /DIR=`"$installDir`" /LOG=`"$log`"" -WindowStyle Hidden -PassThru
    $deadline=[DateTime]::UtcNow.AddSeconds(12)
    do {
        if ($update.HasExited) { throw 'Setup exited while the app mutex was present.' }
        Start-Sleep -Milliseconds 150
        $ready=(Test-Path -LiteralPath $log) -and (Select-String -Quiet -SimpleMatch -LiteralPath $log -Pattern 'Audio Switcher update is waiting for the app to exit.')
    } until ($ready -or [DateTime]::UtcNow -gt $deadline)
    if (!$ready) { throw 'Setup did not reach the installation stage while the app mutex was present.' }
    Start-Sleep -Milliseconds 500
    if ($update.HasExited -or (Get-ItemProperty -LiteralPath $registration).DisplayVersion -ne '1.1') { throw 'Setup did not wait for the app to exit.' }
    $mutex.Dispose(); $mutex=$null
    Wait-Setup $update 'Silent upgrade'

    $upgraded=Get-ItemProperty -LiteralPath $registration
    if ($upgraded.DisplayVersion -ne $Version -or $baseline.InstallLocation -ne $upgraded.InstallLocation) {
        throw 'Silent update changed the installation path or failed to update its version.'
    }
    if ((Get-FileHash -LiteralPath $installed).Hash -ne (Get-FileHash -LiteralPath $CurrentBinary).Hash) { throw 'Wrong updated binary.' }
    if ((Get-Content -Raw -LiteralPath $marker) -ne $token) { throw 'Update did not preserve existing data.' }
    if (!(Test-Path -LiteralPath $newLink) -or (Test-Path -LiteralPath $oldLink)) { throw 'Start-menu shortcut was not replaced.' }
    "Verified silent per-user upgrade: 1.1 → $Version, mutex wait, same directory, new executable and shortcut."
} catch {
    if ($log -and (Test-Path -LiteralPath $log)) { Get-Content -LiteralPath $log -Tail 24 | Write-Host }
    elseif (Test-Path -LiteralPath $baselineLog) { Get-Content -LiteralPath $baselineLog -Tail 44 | Write-Host }
    throw
} finally {
    if ($mutex) { $mutex.Dispose() }
    if ($update -and !$update.HasExited) { $update.Kill(); $update.WaitForExit() }
    if (Test-Path -LiteralPath $uninstaller) {
        $cleanup=Start-Process -FilePath $uninstaller -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -WindowStyle Hidden -PassThru
        Wait-Setup $cleanup 'Fixture uninstall'
    }
    foreach ($path in @($oldLink,$newLink,$registration)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -ErrorAction Stop }
    }
}
