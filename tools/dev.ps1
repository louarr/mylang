param(
  [Parameter(Position = 0)]
  [ValidateSet("doctor", "build", "test", "check-golden", "clear-cache")]
  [string]$Command = "doctor",
  [string]$Filter = "",
  [switch]$Clean,
  [switch]$All,
  [int]$Jobs = 8
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$BuildDir = if ($env:MYLANG_BUILD_DIR) { $env:MYLANG_BUILD_DIR } else { Join-Path $RepoRoot "build-cpp" }
$CompilerExe = if ($IsLinux -or $IsMacOS) { Join-Path $BuildDir "mylangc" } else { Join-Path $BuildDir "mylangc.exe" }

function Find-CxxAndSysroot {
  $cxx = if ($env:CXX) { $env:CXX } else { "" }
  if (-not $cxx) {
    $cmd = Get-Command g++ -ErrorAction SilentlyContinue
    if ($cmd) { $cxx = $cmd.Source }
  }
  $sysroot = ""
  if ($cxx -and (Test-Path $cxx)) {
    $binDir = Split-Path $cxx -Parent
    $rootDir = Split-Path $binDir -Parent
    $incCheck = Join-Path $rootDir "include\wchar.h"
    $mingwIncCheck = Join-Path $rootDir "x86_64-w64-mingw32\include\wchar.h"
    if ((Test-Path $incCheck) -and -not (Test-Path $mingwIncCheck)) {
      $sysroot = $rootDir -replace '\\', '/'
    }
  }
  return @{ Cxx = ($cxx -replace '\\', '/'); Sysroot = $sysroot }
}

function Find-Clang {
  if ($env:MYLANG_CLANG -and (Test-Path $env:MYLANG_CLANG)) { return $env:MYLANG_CLANG }
  $cmd = Get-Command clang -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  $cands = @(
    "C:\Program Files\LLVM\bin\clang.exe",
    "C:\bin\llvm-mingw\bin\clang.exe",
    "C:\llvm-mingw\bin\clang.exe",
    (Join-Path $HOME "bin\llvm-mingw\bin\clang.exe"),
    "C:\msys64\ucrt64\bin\clang.exe",
    "C:\msys64\mingw64\bin\clang.exe"
  )
  foreach ($c in $cands) {
    if ($c -and (Test-Path $c)) { return $c }
  }
  return ""
}

function Get-UnregisteredGoldenTests {
  $cmakeText = Get-Content -Raw (Join-Path $RepoRoot "CMakeLists.txt")
  $missing = @()
  Get-ChildItem (Join-Path $RepoRoot "tests\golden\*.myl") | Sort-Object Name | ForEach-Object {
    $rel = "tests/golden/$($_.Name)"
    if ($cmakeText -notmatch [regex]::Escape($rel)) {
      $missing += $_.BaseName
    }
  }
  return $missing
}

switch ($Command) {
  "doctor" {
    $cmake = Get-Command cmake -ErrorAction SilentlyContinue
    $ninja = Get-Command ninja -ErrorAction SilentlyContinue
    $tc = Find-CxxAndSysroot
    $clang = Find-Clang
    $rtCache = Join-Path ([System.IO.Path]::GetTempPath()) "mylangc\rt_cache"
    $cachedCount = if (Test-Path $rtCache) { (Get-ChildItem $rtCache -File -Filter "*.o*" | Measure-Object).Count } else { 0 }
    $missing = Get-UnregisteredGoldenTests

    Write-Host "cmake:    $(if ($cmake) { $cmake.Source } else { 'MISSING' })"
    Write-Host "ninja:    $(if ($ninja) { $ninja.Source } else { 'MISSING' })"
    Write-Host "cxx:      $(if ($tc.Cxx) { $tc.Cxx } else { 'MISSING' })"
    if ($tc.Sysroot) { Write-Host "sysroot:  $($tc.Sysroot) (auto-detected w64devkit)" }
    Write-Host "clang:    $(if ($clang) { $clang } else { 'MISSING' })"
    Write-Host "mylangc:  $(if (Test-Path $CompilerExe) { $CompilerExe } else { 'not built yet' })"
    Write-Host "rt_cache: $cachedCount cached object(s) in $rtCache"
    Write-Host "golden:   $($missing.Count) unregistered test(s) in tests/golden/"
  }

  "build" {
    $needConfig = $Clean -or -not (Test-Path (Join-Path $BuildDir "build.ninja"))
    if ($needConfig) {
      if ($Clean -and (Test-Path (Join-Path $BuildDir "CMakeCache.txt"))) {
        Remove-Item (Join-Path $BuildDir "CMakeCache.txt") -Force
      }
      if ($env:CMAKE_PRESET) {
        & cmake --preset $env:CMAKE_PRESET
      } else {
        $tc = Find-CxxAndSysroot
        $cfgArgs = @("-S", $RepoRoot, "-B", $BuildDir, "-G", "Ninja")
        if ($tc.Cxx) { $cfgArgs += "-DCMAKE_CXX_COMPILER=$($tc.Cxx)" }
        if ($tc.Sysroot) { $cfgArgs += "-DCMAKE_SYSROOT=$($tc.Sysroot)" }
        & cmake @cfgArgs
      }
      if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    $buildArgs = @("--build", $BuildDir)
    if ($Clean) { $buildArgs += "--clean-first" }
    & cmake @buildArgs
    exit $LASTEXITCODE
  }

  "test" {
    if (-not (Test-Path $CompilerExe)) {
      & $PSCommandPath build
      if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    $ctArgs = @("--test-dir", $BuildDir, "--output-on-failure", "-j", "$Jobs")
    if ($Filter) { $ctArgs += @("-R", $Filter) }
    & ctest @ctArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    if ($All) {
      & $CompilerExe run (Join-Path $RepoRoot "examples\mail_client") -- --headless-check
      exit $LASTEXITCODE
    }
  }

  "check-golden" {
    $missing = Get-UnregisteredGoldenTests
    if ($missing.Count -eq 0) {
      Write-Host "All tests/golden/*.myl files are registered in CMakeLists.txt."
      exit 0
    }
    Write-Host "Unregistered golden tests ($($missing.Count)):"
    $missing | ForEach-Object { Write-Host "  - $_" }
    exit 1
  }

  "clear-cache" {
    $rtCache = Join-Path ([System.IO.Path]::GetTempPath()) "mylangc\rt_cache"
    if (Test-Path $rtCache) {
      Remove-Item -Recurse -Force $rtCache
      Write-Host "Cleared $rtCache"
    } else {
      Write-Host "Cache already empty ($rtCache)"
    }
  }
}
