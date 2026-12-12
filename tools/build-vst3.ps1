$ErrorActionPreference = 'Continue'
Set-Location $PSScriptRoot/..
$root = (Get-Location).Path

New-Item -ItemType Directory -Force -Path "$root/build/tmp" | Out-Null
$env:TMP  = "$root/build/tmp"
$env:TEMP = $env:TMP

$vcvars = 'C:/Program Files (x86)/Microsoft Visual Studio/2019/BuildTools/VC/Auxiliary/Build/vcvars64.bat'
$envDump = cmd /c "call `"$vcvars`" && set"
foreach ($line in $envDump) {
  if ($line -match '^([A-Za-z_][A-Za-z0-9_]*)=(.*)$') {
    $name = $Matches[1]
    if ($name -notin @('TMP','TEMP')) { Set-Item -Path "Env:$name" -Value $Matches[2] }
  }
}

$cmake = Join-Path $root 'tools/cmake-3.29.6-windows-x86_64/bin/cmake.exe'
& $cmake --build build --target SC_EQUALIZER_VST3 *> build.log
$exit = $LASTEXITCODE
Write-Output "BUILD EXIT = $exit"
$errs = Select-String -Path build.log -Pattern 'error' | Select-Object -First 12
if ($errs) { $errs | ForEach-Object { $_.Line } }
else { Write-Output 'Nessun errore di build.' }
