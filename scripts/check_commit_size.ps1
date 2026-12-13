param(
    [int]$MaxLines = 600
)

$ErrorActionPreference = 'Stop'

$numstat = git diff --cached --numstat
if (-not $numstat) {
    exit 0
}

$totalAdded = 0
$totalDeleted = 0
$breakdown = @()

foreach ($line in $numstat) {
    if ([string]::IsNullOrWhiteSpace($line)) {
        continue
    }
    $parts = $line -split "`t", 3
    if ($parts.Length -lt 3) {
        continue
    }
    $added = if ($parts[0] -eq '-') { 0 } else { [int]$parts[0] }
    $deleted = if ($parts[1] -eq '-') { 0 } else { [int]$parts[1] }
    $file = $parts[2]

    $totalAdded += $added
    $totalDeleted += $deleted
    $breakdown += [PSCustomObject]@{
        Added   = $added
        Deleted = $deleted
        Total   = ($added + $deleted)
        File    = $file
    }
}

$totalChanged = $totalAdded + $totalDeleted

if ($totalChanged -gt $MaxLines) {
    Write-Host ""
    Write-Host "ERROR: Staged commit changes $totalChanged lines (+$totalAdded / -$totalDeleted), exceeding the max limit of $MaxLines lines." -ForegroundColor Red
    Write-Host "Please split this commit into smaller atomic commits:" -ForegroundColor Yellow
    $breakdown | Sort-Object Total -Descending | Format-Table -AutoSize
    exit 1
}

Write-Host "Commit size check passed: $totalChanged / $MaxLines lines (+$totalAdded / -$totalDeleted)." -ForegroundColor Green
exit 0
