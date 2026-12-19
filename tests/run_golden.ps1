param(
  [Parameter(Mandatory = $true)][string]$Compiler,
  [Parameter(Mandatory = $true)][string]$Source,
  [Parameter(Mandatory = $true)][string]$Expected
)

$ErrorActionPreference = "Stop"
$utf8 = [System.Text.UTF8Encoding]::new($false)
[Console]::OutputEncoding = $utf8

$psi = [System.Diagnostics.ProcessStartInfo]::new()
$psi.FileName = $Compiler
$psi.Arguments = "run `"$Source`""
$psi.UseShellExecute = $false
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError = $true
$psi.StandardOutputEncoding = $utf8
$psi.StandardErrorEncoding = $utf8

$proc = [System.Diagnostics.Process]::Start($psi)
$outTask = $proc.StandardOutput.ReadToEndAsync()
$errTask = $proc.StandardError.ReadToEndAsync()
$proc.WaitForExit()
$stdout = $outTask.GetAwaiter().GetResult()
$stderr = $errTask.GetAwaiter().GetResult()
$code = $proc.ExitCode

if ($code -ne 0) {
  Write-Host "program exited $code"
  if ($stdout) { Write-Host $stdout }
  if ($stderr) { Write-Host $stderr }
  exit 1
}

$actualText = ($stdout -replace "`r+`n", "`n").TrimEnd()
$expectedRaw = Get-Content -Raw -Encoding UTF8 $Expected
if ($null -eq $expectedRaw) { $expectedRaw = "" }
$expectedText = ($expectedRaw -replace "`r`n", "`n").TrimEnd()
if ($actualText -ne $expectedText) {
  Write-Host "stdout mismatch"
  Write-Host "--- expected ---"
  Write-Host $expectedText
  Write-Host "--- actual ---"
  Write-Host $actualText
  exit 1
}
exit 0
