$ErrorActionPreference = 'Stop'
$log = 'C:\Users\ASUS\Desktop\Projects\VST\SC Equalizer\tools\install-result.txt'
try {
  $src = 'C:\Users\ASUS\Desktop\Projects\VST\SC Equalizer\Rilascio\SC Equalizer.vst3'
  $vst3root = 'C:\Program Files\Common Files\VST3'
  $dest = Join-Path $vst3root 'SC Equalizer.vst3'
  if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
  Copy-Item -Recurse -Force $src $vst3root
  $srcHash = (Get-FileHash (Join-Path $src 'Contents\x86_64-win\SC Equalizer.vst3')).Hash
  $dstHash = (Get-FileHash (Join-Path $dest 'Contents\x86_64-win\SC Equalizer.vst3')).Hash
  if ($srcHash -ne $dstHash) { throw 'Hash di destinazione diverso dalla sorgente: file bloccato o copia parziale' }
  'INSTALLAZIONE OK - hash verificato' | Out-File $log
  exit 0
} catch {
  ('ERRORE: ' + ($_.Exception | Out-String)) | Out-File $log
  exit 1
}
