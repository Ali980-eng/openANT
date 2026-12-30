<#
.SYNOPSIS
    ant - Run an interpreter version or retrieve project information.

.DESCRIPTION
    Select -v1, -v2, or -v3 to build and run that interpreter.
    Use -file <path> to run a source file; omit -file for interactive mode.
    Informational commands remain available:
    --author          : Display the name of author.
    --brief           : Display a brief text about the project.
    --version         : Display the script version.
    --license         : Display the content of the license file.
    --help            : Display general usage help.
    --help <path>     : Display documentation for a specific library.

.PARAMETER Command
    An informational command: --version, --license, --author, --brief, or --help.

.PARAMETER Path
    Optional library path for --help command

.PARAMETER File
    ANT source file to execute with a selected interpreter version.

.EXAMPLE
    .\ant.ps1 -v1 -file .\example\hello_world.ant
    .\ant.ps1 -v2 -file .\features.ant
    .\ant.ps1 -v3 -file .\example\antv3_control_flow.ant
    .\ant.ps1 -v3
    .\ant.ps1 --author
    .\ant.ps1 --brief
    .\ant.ps1 --version
    .\ant.ps1 --license
    .\ant.ps1 --help
    .\ant.ps1 --help ./enum.hpp
    .\ant.ps1 --help ./test.hpp
#>

param(
    [Parameter(Position = 0)]
    [ValidateSet('--version', '--license', '--author', '--brief', '--help')]
    [string]$Command = $null,

    [Parameter(Position = 1)]
    [string]$Path = $null,

    [switch]$v1,
    [switch]$v2,
    [switch]$v3,
    [string]$File = $null
)

# ===================== Global Settings =====================
$script:Version = "3.0"
$script:LicenseFile = Join-Path -Path $PSScriptRoot -ChildPath "LICENSE"
$script:HelpRoot = "help"
$script:briefFile = Join-Path -Path $PSScriptRoot -ChildPath "documentation\brief.txt"

# ===================== Helper Functions =====================

function Show-Version {
    Write-Host "ant version $script:Version" -ForegroundColor Green
}

function Show-License {
    if (Test-Path $script:LicenseFile) {
        Write-Host "`n=== LICENSE ===`n" -ForegroundColor Yellow
        Get-Content $script:LicenseFile | ForEach-Object { Write-Host $_ }
    }
    else {
        Write-Error "License file not found: $script:LicenseFile"
        Write-Host "Restore the LICENSE file in the repository root." -ForegroundColor Red
    }
}

function Show-Brief {
    if (Test-Path $script:briefFile) {
        Write-Host "`n=============== BRIEF ===============`n" -ForegroundColor Yellow
        Get-Content $script:briefFile | ForEach-Object { Write-Host $_ }
    }
    else {
        Write-Error "Brief file not found: $script:briefFile"
        Write-Host "Restore documentation\brief.txt or update the brief path." -ForegroundColor Red
    }
}

function Show-Help {
    $helpText = @'
===========================================
        ant - Information System
===========================================

Usage:
    .\ant.ps1 -v1 [-file <source.ant>]
    .\ant.ps1 -v2 [-file <source.ant>]
    .\ant.ps1 -v3 [-file <source.ant>]
    .\ant.ps1 --author
    .\ant.ps1 --brief
    .\ant.ps1 --version
    .\ant.ps1 --license
    .\ant.ps1 --help
    .\ant.ps1 --help <path>

Options:
    -v1                     : Build and run the ANT v1 interpreter.
    -v2                     : Build and run the ANT v2 interpreter.
    -v3                     : Build and run the ANT v3 interpreter.
    -file <source.ant>      : Run a source file; omit to use interactive mode.
    --author                : Show the name of the author.
    --brief                 : Show a brief text.
    --version               : Show script version.
    --license                : Show license content (from LICENSE).
    --help                  : Show this help message.
    --help <path>           : Show documentation for a specific library.
                              <path> is the library file path (e.g., lite/micros.h).
                              The script looks for documentation at:
                              documentation/text/<path_without_extension>.txt

Examples:
    .\ant.ps1 --help '$'
    .\ant.ps1 --help '-'

Note:
    - The documentation root folder is 'documentation/text' relative to the script location.
    - Path separators can be '/' or '\' and are handled correctly.
    - Any file extension is removed and replaced with .txt.
'@
    Write-Host $helpText -ForegroundColor White
}

function Invoke-AntVersion {
    param(
        [Parameter(Mandatory = $true)]
        [ValidateSet('v1', 'v2', 'v3')]
        [string]$Version,

        [string]$SourceFile
    )

    $make = Get-Command mingw32-make -ErrorAction SilentlyContinue
    if (-not $make) {
        $make = Get-Command make -ErrorAction SilentlyContinue
    }
    if (-not $make) {
        throw "GNU Make was not found. Install MinGW-w64 make or add make to PATH."
    }

    Push-Location $PSScriptRoot
    try {
        & $make.Source "compile-$Version"
        if ($LASTEXITCODE -ne 0) {
            throw "Build target compile-$Version failed with exit code $LASTEXITCODE."
        }
    }
    finally {
        Pop-Location
    }

    $executable = Join-Path $PSScriptRoot "bin\ant$Version.exe"
    if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
        throw "Build succeeded but the interpreter executable was not found: $executable"
    }

    if ($SourceFile) {
        $resolvedFile = Resolve-Path -LiteralPath $SourceFile -ErrorAction Stop
        & $executable --run $resolvedFile.Path
    }
    else {
        & $executable --cli
    }
    exit $LASTEXITCODE
}

function Search-Help {
    param([string]$LibraryPath)

    # Normalize path separators to Windows backslash
    $normalizedPath = $LibraryPath -replace '/', '\'

    # Remove extension (everything after the last dot)
    $withoutExt = $normalizedPath -replace '\.[^.]*$', ''

    # Build the documentation file path inside help
    $docFileRelative = Join-Path -Path $script:HelpRoot -ChildPath "$withoutExt.txt"

    # Get absolute path (based on script location)
    $docFullPath = Join-Path -Path $PSScriptRoot -ChildPath $docFileRelative

    Write-Host "Looking for documentation of: $LibraryPath" -ForegroundColor Cyan
    Write-Host "Expected documentation file: $docFileRelative" -ForegroundColor DarkGray

    if (Test-Path $docFullPath) {
        Write-Host "`n=== Documentation for: $LibraryPath ===`n" -ForegroundColor Yellow
        Get-Content $docFullPath | ForEach-Object { Write-Host $_ }
    }
    else {
        Write-Error "Documentation file not found: $docFileRelative"
        Write-Host "Please ensure the file exists at: $docFullPath" -ForegroundColor Red
        exit 1
    }
}

# ===================== Main Logic =====================

$selectedVersions = @()
if ($v1) { $selectedVersions += 'v1' }
if ($v2) { $selectedVersions += 'v2' }
if ($v3) { $selectedVersions += 'v3' }

if ($selectedVersions.Count -gt 1) {
    Write-Error "Select only one interpreter version: -v1, -v2, or -v3."
    exit 2
}
elseif ($selectedVersions.Count -eq 1) {
    if ($Command) {
        Write-Error "Do not combine a version selector with an informational command."
        exit 2
    }
    try {
        Invoke-AntVersion -Version $selectedVersions[0] -SourceFile $File
    }
    catch {
        Write-Error $_
        exit 1
    }
}
elseif ($File) {
    Write-Error "-file requires one interpreter selector: -v1, -v2, or -v3."
    exit 2
}
elseif (-not $Command) {
    Show-Help
}
elseif ($Command -eq "--author") {
    Write-Host "author: Ali Lafi (acting under the pseudonym `Ken Roth`)"
}
elseif ($Command -eq "--version") {
    Show-Version
}
elseif ($Command -eq "--license") {
    Show-License
}
elseif ($Command -eq "--brief") {
    Show-Brief
}
elseif ($Command -eq "--help") {
    if ($Path) {
        Search-Help -LibraryPath $Path
    }
    else {
        Show-Help
    }
}