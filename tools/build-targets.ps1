param([string[]]$Targets = @('SC_EQUALIZER_VST3','SC_DSP_TESTS'), [switch]$RunTests)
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
foreach ($t in $Targets) {
  & $cmake --build build --target $t *> build.log
  $exit = $LASTEXITCODE
  Write-Output "BUILD $t EXIT = $exit"
  if ($exit -ne 0) {
    (Select-String -Path build.log -Pattern 'error' | Select-Object -First 12) | ForEach-Object { $_.Line }
    exit 1
  }
}

if ($RunTests) {
  $exe = Get-ChildItem "$root/build/SC_DSP_TESTS_artefacts" -Recurse -Filter '*.exe' | Select-Object -First 1 -ExpandProperty FullName
  Write-Output "TEST EXE: $exe"
  & $exe
  Write-Output "TEST EXIT = $LASTEXITCODE"
}
