param(
  [Parameter(Mandatory = $true)][string]$Compiler,
  [Parameter(Mandatory = $true)][string]$Source,
  [Parameter(Mandatory = $true)][string]$Expected
)

$ErrorActionPreference = "Continue"
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$raw = & $Compiler run $Source 2>&1
$code = $LASTEXITCODE
# Keep stdout-like lines; drop compiler/linker warnings on stderr
$lines = @()
foreach ($item in @($raw)) {
  $text = "$item"
  if ($text -match '^warning:') { continue }
  if ($text -match '^clang: warning:') { continue }
  if ($text -match ': error:') { continue }
  if ($text -match '\.myl: error:') { continue }
  $lines += $text
}
$actualText = ($lines -join "`n").TrimEnd() -replace "`r`n", "`n"
if ($code -ne 0) {
  Write-Host "program exited $code"
  Write-Host ($raw | Out-String)
  exit 1
}
$expectedText = (Get-Content -Raw -Encoding UTF8 $Expected).TrimEnd() -replace "`r`n", "`n"
if ($actualText -ne $expectedText) {
  Write-Host "stdout mismatch"
  Write-Host "--- expected ---"
  Write-Host $expectedText
  Write-Host "--- actual ---"
  Write-Host $actualText
  exit 1
}
exit 0
