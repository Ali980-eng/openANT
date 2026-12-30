<#
.SYNOPSIS
    Stages paths, commits staged changes, and pushes to a remote branch.
.DESCRIPTION
    Usage:
      .\git_update.ps1 <path1> [path2 ...] -- <commit_message> <remote_url> <branch>

    PowerShell consumes the -- argument-parsing token, so the script treats
    the final three arguments as the commit message, remote URL, and branch.
#>

$ScriptArgs = @($args)
$Separator = [Array]::IndexOf($ScriptArgs, '--')

if ($Separator -ge 0) {
    if ($Separator -gt 0) {
        $Paths = @($ScriptArgs[0..($Separator - 1)])
    }
    else {
        $Paths = @()
    }

    if ($Separator -lt ($ScriptArgs.Count - 1)) {
        $RemainingArgs = @($ScriptArgs[($Separator + 1)..($ScriptArgs.Count - 1)])
    }
    else {
        $RemainingArgs = @()
    }
}
elseif ($ScriptArgs.Count -ge 4) {
    $Paths = @($ScriptArgs[0..($ScriptArgs.Count - 4)])
    $RemainingArgs = @($ScriptArgs[($ScriptArgs.Count - 3)..($ScriptArgs.Count - 1)])
}
else {
    Write-Error "Usage: .\git_update.ps1 <path1> [path2 ...] -- <commit_message> <remote_url> <branch>"
    exit 1
}

if ($Paths.Count -lt 1) {
    Write-Error "Error: at least one path is required before '--'."
    exit 1
}

if ($RemainingArgs.Count -ne 3) {
    Write-Error "Error: exactly three arguments must follow '--': message, URL, branch."
    Write-Error "Usage: .\git_update.ps1 <path1> [path2 ...] -- <commit_message> <remote_url> <branch>"
    exit 1
}

$Message = $RemainingArgs[0]
$RemoteUrl = $RemainingArgs[1]
$Branch = $RemainingArgs[2]

$GitRoot = & git rev-parse --is-inside-work-tree 2>$null
if ($LASTEXITCODE -ne 0 -or $GitRoot -ne 'true') {
    Write-Error "Error: current directory is not a git repository."
    exit 1
}

Write-Host "» staging: $($Paths -join ' ')"
& git add -- @Paths
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

& git diff --cached --quiet
$DiffExitCode = $LASTEXITCODE
if ($DiffExitCode -eq 0) {
    Write-Host "» nothing to commit, skipping commit step."
}
elseif ($DiffExitCode -eq 1) {
    Write-Host "» committing: $Message"
    & git commit -m $Message
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}
else {
    Write-Error "Error: git diff failed with exit code $DiffExitCode."
    exit $DiffExitCode
}

Write-Host "» pushing to $RemoteUrl (branch: $Branch)"
& git push $RemoteUrl $Branch
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

Write-Host "✓ done."
