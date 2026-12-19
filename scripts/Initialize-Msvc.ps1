# Copies the selected Visual Studio and SDK build components into the project.
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$vs = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio'
$kit = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$toolsDir = Join-Path $root '.tools'
$msvc = @(Get-ChildItem (Join-Path $vs '*\BuildTools\VC\Tools\MSVC\*') -Directory |
    Sort-Object { [version]$_.Name } -Descending)
$sdk = Get-ChildItem (Join-Path $kit 'Lib') -Directory |
    Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (!$msvc -or !$sdk) { throw 'MSVC Build Tools and Windows SDK are required.' }

function Copy-Tree($source, $destination) {
    if (!(Test-Path -LiteralPath $source -PathType Container)) { throw "Missing $source" }
    robocopy.exe $source $destination /E /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copy failed: $source" }
}

foreach ($arch in @('x86','x64','arm64')) {
    $hostArch = if ($arch -eq 'x86') { 'Hostx86' } else { 'Hostx64' }
    $source = $msvc.Where({
        Test-Path (Join-Path $_.FullName "bin\$hostArch\$arch\cl.exe")
    }, 'First') | Select-Object -First 1
    if (!$source) { throw "MSVC compiler missing for $arch" }
    $destination = Join-Path $toolsDir "msvc\$arch"
    Copy-Tree (Join-Path $source.FullName "bin\$hostArch\$arch") (Join-Path $destination 'bin')
    Copy-Tree (Join-Path $source.FullName 'include') (Join-Path $destination 'include')
    Copy-Tree (Join-Path $source.FullName "lib\$arch") (Join-Path $destination 'lib')
    foreach ($sub in @('um','ucrt')) {
        Copy-Tree (Join-Path $sdk.FullName "$sub\$arch") (Join-Path $toolsDir "sdk\lib\$sub\$arch")
    }
}
foreach ($sub in @('ucrt','um','shared')) {
    Copy-Tree (Join-Path $kit "Include\$($sdk.Name)\$sub") (Join-Path $toolsDir "sdk\include\$sub")
}
Copy-Tree (Join-Path $kit "bin\$($sdk.Name)\x64") (Join-Path $toolsDir 'sdk\bin')
