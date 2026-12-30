param([string]$Ant = ".\bin\antv3.exe")

$tests = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent $tests
$antPath = if ([System.IO.Path]::IsPathRooted($Ant)) {
    $Ant
} else {
    Join-Path $root $Ant
}
$antPath = [System.IO.Path]::GetFullPath($antPath)
$program = Join-Path $tests "antv3_core.ant"
$expectedFile = Join-Path $tests "antv3_core.expected"

if (-not (Test-Path -LiteralPath $antPath -PathType Leaf)) {
    Write-Error "Interpreter not found: $antPath"
    exit 2
}

$output = & $antPath --run $program 2>&1
$exitCode = $LASTEXITCODE
$actual = (($output | ForEach-Object { "$_" }) -join "`n").TrimEnd()
$expected = ((Get-Content -LiteralPath $expectedFile -Raw) -replace "`r`n", "`n").TrimEnd()

if ($exitCode -eq 0 -and $actual -ceq $expected) {
    Write-Host "PASS: ANT v3 output tests" -ForegroundColor Green
} else {
    if ($exitCode -ne 0) {
        Write-Host "FAIL: interpreter exited with code $exitCode" -ForegroundColor Red
    }
    $actualLines = $actual -split "`n"
    $expectedLines = $expected -split "`n"
    $max = [Math]::Max($actualLines.Count, $expectedLines.Count)
    for ($i = 0; $i -lt $max; $i++) {
        $got = if ($i -lt $actualLines.Count) { $actualLines[$i] } else { "<missing>" }
        $want = if ($i -lt $expectedLines.Count) { $expectedLines[$i] } else { "<missing>" }
        if ($got -cne $want) {
            Write-Host ("FAIL at output line {0}" -f ($i + 1)) -ForegroundColor Red
            Write-Host "  expected: $want"
            Write-Host "  actual:   $got"
            break
        }
    }
    exit 1
}

$errors = @(
    @{ File = "antv3_divide_by_zero.ant"; Message = "division by zero" },
    @{ File = "antv3_invalid_memory.ant"; Message = "1 MiB limit" }
)
foreach ($case in $errors) {
    $errorProgram = Join-Path $tests $case.File
    $errorOutput = & $antPath --run $errorProgram 2>&1
    $errorCode = $LASTEXITCODE
    $errorText = ($errorOutput | ForEach-Object { "$_" }) -join "`n"
    if ($errorCode -eq 0 -or $errorText -notmatch [Regex]::Escape($case.Message)) {
        Write-Host "FAIL: expected an error containing '$($case.Message)' for $($case.File)" -ForegroundColor Red
        Write-Host $errorText
        exit 1
    }
}

Write-Host "PASS: ANT v3 error handling tests" -ForegroundColor Green
exit 0
