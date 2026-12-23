# Builds PUDForge (Release) and starts it: one command after a change.
#
#   .\scripts\run.ps1            build, then start build\Release\PUDForge.exe
#   .\scripts\run.ps1 map.pud    the same, and open the map
#   .\scripts\run.ps1 -NoBuild   start the last build
#
# A PUDForge.exe that runs from this build folder blocks the link (LNK1104), so it is asked to close first, as its
# close box would (it asks about unsaved maps). The build stops when it is still open.
param(
  [switch]$NoBuild,
  [Parameter(ValueFromRemainingArguments = $true)][string[]]$Files
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "build\Release\PUDForge.exe"

if (-not $NoBuild) {
  $running = Get-Process PUDForge -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe }
  foreach ($p in $running) {
    [void]$p.CloseMainWindow()
    if (-not $p.WaitForExit(15000)) { throw "PUDForge is still open (pid $($p.Id)): close it, then run this again." }
  }
  if (-not (Test-Path (Join-Path $root "build\CMakeCache.txt"))) {
    cmake -S (Join-Path $root "src") -B (Join-Path $root "build") -G "Visual Studio 17 2022" -A x64
    if ($LASTEXITCODE) { throw "cmake configure failed" }
  }
  cmake --build (Join-Path $root "build") --config Release -- -m
  if ($LASTEXITCODE) { throw "the build failed" }
}
if (-not (Test-Path $exe)) { throw "no ${exe}: run without -NoBuild" }
& $exe --version
if ($Files) { Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) -ArgumentList ($Files | ForEach-Object { '"' + (Resolve-Path $_) + '"' }) }
else { Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) }
