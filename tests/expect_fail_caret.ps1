param(
  [Parameter(Mandatory = $true)][string]$Compiler,
  [Parameter(Mandatory = $true)][string]$Source
)

$out = & $Compiler check $Source 2>&1 | Out-String
if ($LASTEXITCODE -eq 0) {
  Write-Host "expected check to fail for $Source"
  exit 1
}
if ($out -notmatch '(?m)^\s*\^') {
  Write-Host "expected caret line in diagnostic for $Source"
  Write-Host $out
  exit 1
}
exit 0