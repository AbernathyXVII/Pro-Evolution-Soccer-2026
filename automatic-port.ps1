param(
  [ValidateRange(1, 10000)]
  [int]$MaxCycles = 10000,
  # The short virtual-time sample is useful for inexpensive discovery near
  # boot.  The full run follows PES's real-time title/menu path (including
  # the automatic prompt choices) and is what discovers code after Start
  # Game.  Both paths compile with at most two jobs.
  [switch]$FullStartup
)

Set-Location $PSScriptRoot
$log = 'games\pes5\build\port\automatic-progress.log'
$vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
$cmake = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$buildDir = Join-Path $PSScriptRoot 'games\pes5\build\port\cmake-gdi-z7'
$buildCommand = '"' + $vcvars + '" >nul && "' + $cmake + '" --build "' + $buildDir + '" --parallel 2'
# Keep the precise card trace in the automation log only for the full route;
# it lets us stop and inspect the first real save/load request without adding
# noise to the lightweight boot sampler.
if ($FullStartup) { $env:PS2HOST_MC_LOG = '1' }
$previous = ''
$unchanged = 0
for ($i = 1; $i -le $MaxCycles; $i++) {
  py -3 -c "import sys;sys.path[:0]=[r'engine\tools',r'engine'];import port;port.generate(port.game_config.load(r'games\pes5'))" *>> $log
  if ($LASTEXITCODE) { break }
  $built = $false
  for ($attempt = 1; $attempt -le 3; $attempt++) {
    cmd /d /c $buildCommand *>> $log
    if ($LASTEXITCODE -eq 0) { $built = $true; break }
    Add-Content $log "cycle ${i}: build attempt ${attempt} failed; retrying after a transient file lock"
    Start-Sleep -Seconds $attempt
  }
  if (!$built) { break }
  # A deterministic virtual sample finds early boot code cheaply.  After
  # Start Game, use the full path: it advances the same input/IOP/card code a
  # player reaches, still without opening a window or starting audio.
  if ($FullStartup) {
    py -3 -c "import sys;sys.path[:0]=[r'engine\tools',r'engine'];import port;g=port.game_config.load(r'games\pes5');port.run(g,r'games\pes5\build\port\cmake-gdi-z7\pes5.exe',['--timeout','60'])" *>> $log
  } else {
    py -3 -c "import sys;sys.path[:0]=[r'engine\tools',r'engine'];import port;g=port.game_config.load(r'games\pes5');port.run(g,r'games\pes5\build\port\cmake-gdi-z7\pes5.exe',['--virtual-time','--until-frame','120','--timeout','20','--limit','35'])" *>> $log
  }
  $stop = [regex]::Match((Get-Content games\pes5\build\port\report.txt -Raw), 'stopped: (.+)').Groups[1].Value.Trim()
  Add-Content $log "cycle ${i}: $stop"
  # A fresh runtime copy can first appear in discovered.txt after the run that
  # reports it.  Its translated source is therefore available to the *next*
  # iteration; do not mistake one repeated stop for a permanent stall.  Two
  # consecutive repeats after that grace pass are a genuine lack of progress.
  if (!$stop) { break }
  if ($stop -eq $previous) {
    ++$unchanged
    if ($unchanged -ge 2) { break }
  } else {
    $unchanged = 0
  }
  $previous = $stop
}
