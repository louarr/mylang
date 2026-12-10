param(
  [Parameter(Mandatory = $true)][string]$Compiler,
  [Parameter(Mandatory = $true)][string]$Source
)

& $Compiler check $Source 2>&1 | Out-Null
if ($LASTEXITCODE -eq 0) {
  Write-Host "expected check to fail for $Source"
  exit 1
}
exit 0