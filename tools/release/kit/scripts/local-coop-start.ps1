# Local co-op from the game (its Local co-op page, Start the games / Start missing games): the module of game 1 runs
# this once game 1 hosts the session (docs/play-lan.md, "Two to four players on one PC"). It starts the games of
# players 2 to -Players that do not run yet, into that session, as Start Squadala's local co-op start does
# (local-coop.ps1: the same folders, files, controllers and frame cap), and writes what happened to -Result.
param(
    [Parameter(Mandatory = $true)][string]$Kit,
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][int]$Players,
    [Parameter(Mandatory = $true)][int]$Port,
    [Parameter(Mandatory = $true)][string]$Password,
    [int]$HostPid = 0,
    [string]$Result = '',
    [switch]$Restart,  # (row 446: game 1, started alone, is restarted first with its part's shape: local-coop.ps1 Restart-KitLocalHost)
    # (R2, Place the windows: the seats the player confirmed to restart into their new shape, e.g. 1,2,3; '' = a first press)
    [string]$Reshape = '',
    [switch]$KeepHost,  # (R2: this launcher runs inside game 1's job, so game 1 is never restarted)
    [switch]$PlaceOnly  # (R2: game 1's module after a game came back from Longshot's own restart: move the windows, nothing else, no -Result)
)
$ErrorActionPreference = 'Continue'
# Row 508: this runs hidden (the module starts it with no window), so its lines go to the kit's logs\local-coop-start.log
# (collect-logs takes logs\*.log). Not logs\local-coop.log: Show-KitLocalProblem / Write-KitLocalLog append to that one,
# and a transcript holding it open would make those writes fail.
$transcript = $false
try {
    $tlog = Join-Path $Kit 'logs\local-coop-start.log'
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $tlog) | Out-Null
    Start-Transcript -LiteralPath $tlog -Append -Force -ErrorAction Stop | Out-Null
    $transcript = $true
} catch { }
try {
    . (Join-Path $PSScriptRoot 'local-coop.ps1')
    $games = @(Add-KitLocalCoop $Kit $Exe $Players $Port $Password $HostPid $Result -Restart:$Restart -Reshape $Reshape -KeepHost:$KeepHost -PlaceOnly:$PlaceOnly)
    foreach ($g in $games) { try { & (Join-Path $PSScriptRoot 'problem-send.ps1') -Watch $g.Id } catch { } }
    $code = 0
} catch {
    Write-Host "The launcher stopped: $($_.Exception.Message)"
    if ($Result -and -not $PlaceOnly) { try { [System.IO.File]::WriteAllText($Result, "started=`r`nrunning=`r`nfailed=`r`nproblem=The launcher stopped: $($_.Exception.Message)`r`n") } catch { } }
    $code = 1
}
if ($transcript) { try { Stop-Transcript | Out-Null } catch { } }
exit $code
