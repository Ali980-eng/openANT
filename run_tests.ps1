# Usage:  .\tests\run_tests.ps1 [-Ant .\bin\ant.exe]
param([string]$Ant = ".\bin\antv2.exe")

$here = Split-Path -Parent $MyInvocation.MyCommand.Path

# Run the interpreter and normalise line endings (Windows writes \r\n).
$actual   = ((& $Ant --run (Join-Path $here "features.ant") 2>&1) -join "`n").TrimEnd()
$expected = ((Get-Content (Join-Path $here "features.expected") -Raw) -replace "`r`n", "`n").TrimEnd()

if ($actual -ceq $expected) {
    Write-Host "PASS: all feature tests match features.expected" -ForegroundColor Green
    exit 0
}

$a = $actual -split "`n"
$e = $expected -split "`n"
$max = [Math]::Max($a.Count, $e.Count)
for ($i = 0; $i -lt $max; $i++) {
    $got  = if ($i -lt $a.Count) { $a[$i] } else { "<missing>" }
    $want = if ($i -lt $e.Count) { $e[$i] } else { "<missing>" }
    if ($got -cne $want) {
        Write-Host ("FAIL at output line {0}" -f ($i + 1)) -ForegroundColor Red
        Write-Host "  expected: $want"
        Write-Host "  actual:   $got"
        break
    }
}
exit 1