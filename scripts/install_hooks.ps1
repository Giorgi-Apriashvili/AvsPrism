$ErrorActionPreference = 'Stop'

$repoRoot = (git rev-parse --show-toplevel).Trim()
$hookPath = Join-Path $repoRoot ".git\hooks\pre-commit"

$hookScript = @'
#!/bin/sh
MAX_LINES=600
STATS=$(git diff --cached --numstat)
if [ -z "$STATS" ]; then
    exit 0
fi

TOTAL=$(printf '%s\n' "$STATS" | awk '{
    if ($1 != "-") added += $1;
    if ($2 != "-") deleted += $2;
} END { printf "%d", added + deleted }')

if [ "$TOTAL" -gt "$MAX_LINES" ]; then
    echo "ERROR: Staged commit changes $TOTAL lines, exceeding the max limit of $MAX_LINES lines." >&2
    printf '%s\n' "$STATS" | awk '{
        a = ($1 == "-") ? 0 : $1;
        d = ($2 == "-") ? 0 : $2;
        printf "  %4d (+%d/-%d) %s\n", a + d, a, d, $3;
    }' >&2
    exit 1
fi

echo "Commit size check passed: $TOTAL / $MAX_LINES lines."
exit 0
'@

$normalized = $hookScript -replace "`r`n", "`n"
[System.IO.File]::WriteAllText($hookPath, $normalized, (New-Object System.Text.UTF8Encoding($false)))
Write-Host "Installed pre-commit hook at $hookPath" -ForegroundColor Green
