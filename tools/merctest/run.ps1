# Replays every golden capture through src/gcc/merc.c and compares byte for byte.
# Usage: tools\merctest\run.ps1 [-Exe build\x64\release\merctest.exe] [captures...]
param([string]$Exe = '', [string[]]$Files = @())
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
if (-not $Exe) { $Exe = Join-Path $root 'build\x64\release\merctest.exe' }
if (-not $Files) { $Files = Get-ChildItem (Join-Path $root 'tests\golden\*.prn') | ForEach-Object FullName }
$tmp = Join-Path ([IO.Path]::GetTempPath()) "merctest-$PID"
New-Item -ItemType Directory $tmp -Force | Out-Null
$fail = 0
foreach ($f in $Files) {
    $name = Split-Path $f -Leaf
    $spec = Join-Path $tmp "$name.spec"; $out = Join-Path $tmp $name
    python -I (Join-Path $PSScriptRoot 'mercref.py') --spec $f | Set-Content -Path $spec -Encoding utf8NoBOM
    & $Exe $spec $out
    if ($LASTEXITCODE) { Write-Host "ERROR  $name (merctest exit $LASTEXITCODE)"; $fail++; continue }
    $a = [IO.File]::ReadAllBytes($f); $b = [IO.File]::ReadAllBytes($out)
    if ($a.Length -eq $b.Length -and [Linq.Enumerable]::SequenceEqual($a, $b)) {
        Write-Host ("MATCH  {0,-40} {1,7} bytes" -f $name, $a.Length)
    } else {
        $i = 0; while ($i -lt [Math]::Min($a.Length, $b.Length) -and $a[$i] -eq $b[$i]) { $i++ }
        Write-Host ("DIFF   {0,-40} at byte {1} (ours {2}, capture {3})" -f $name, $i, $b.Length, $a.Length); $fail++
    }
}
Remove-Item $tmp -Recurse -Force
if ($fail) { Write-Host "$fail capture(s) differ"; exit 1 } else { Write-Host 'All captures match.' }
