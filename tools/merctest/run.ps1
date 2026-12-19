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
# Stamp shoulder: flatten each stamp capture's rows to full power, re-apply merc_stamp_shoulder(), compare.
if (-not $PSBoundParameters.ContainsKey('Files')) {
    $stamp = @{ '1.5x1.5CuttingTest-stamp' = 300; '1.5x1.5CuttingTest-stamp-1mm' = 1000;
                '1.5x1.5CuttingTest-stamp1' = 300; '1.5x1.5CuttingTest-stamp100' = 300 }
    foreach ($n in $stamp.Keys | Sort-Object) {
        $f = Join-Path $root "tests\golden\$n.prn"; $spec = Join-Path $tmp "$n.spec"; $out = Join-Path $tmp "$n-sh.prn"
        python -I (Join-Path $PSScriptRoot 'mercref.py') --spec $f | Set-Content -Path $spec -Encoding utf8NoBOM
        & $Exe $spec $out --shoulder $stamp[$n]
        $a = [IO.File]::ReadAllBytes($f); $b = [IO.File]::ReadAllBytes($out)
        if ($a.Length -eq $b.Length -and [Linq.Enumerable]::SequenceEqual($a, $b)) {
            Write-Host ("MATCH  {0,-40} shoulder, pitch {1} um" -f $n, $stamp[$n])
        } else { Write-Host ("DIFF   {0,-40} shoulder, pitch {1} um" -f $n, $stamp[$n]); $fail++ }
    }
}
Remove-Item $tmp -Recurse -Force
if ($fail) { Write-Host "$fail capture(s) differ"; exit 1 } else { Write-Host 'All captures match.' }
