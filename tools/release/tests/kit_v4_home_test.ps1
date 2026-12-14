# Tests for the kit's coop-kit.txt writer on Longshot v4 (tools/release/kit/scripts/kit-v4-home.ps1, fix-519 3.3 item 2).
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\release\tests\kit_v4_home_test.ps1
$ErrorActionPreference = 'Stop'
. (Join-Path (Split-Path -Parent $PSScriptRoot) 'kit\scripts\kit-paths.ps1')   # (Get-KitV4ModuleHomes)
. (Join-Path (Split-Path -Parent $PSScriptRoot) 'kit\scripts\kit-v4-home.ps1')
$failed = 0
function Check([bool]$Ok, [string]$What) { if ($Ok) { Write-Host "ok   $What" } else { Write-Host "FAIL $What"; $script:failed++ } }
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ('oot-coop-v4home-' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
try {
    $sq = Join-Path $tmp 'Squadala'
    New-Item -ItemType Directory -Force -Path (Join-Path $sq 'longshot-4.0.0\squadala'), (Join-Path $sq 'longshot-3.2.0'), (Join-Path $tmp 'kitA'), (Join-Path $tmp 'kitB') | Out-Null
    $homes = @(Get-KitV4ModuleHomes $sq)
    Check ($homes.Count -eq 1 -and $homes[0] -eq (Join-Path $sq 'longshot-4.0.0\squadala')) 'only version folders with a squadala folder'
    Check (@(Get-KitV4ModuleHomes (Join-Path $tmp 'none')).Count -eq 0) 'no Squadala home: none'
    $file = Join-Path $homes[0] 'coop-kit.txt'
    Check (@(Write-KitCoopKitFile (Join-Path $tmp 'kitA') $homes).Count -eq 1) 'first start writes it'
    Check ((Get-Content -LiteralPath $file -Raw) -eq ((Join-Path $tmp 'kitA') + "`r`n")) 'one line: the kit folder'
    Check (@(Write-KitCoopKitFile (Join-Path $tmp 'kitA') $homes).Count -eq 0) 'the same kit: nothing written'
    Check (@(Write-KitCoopKitFile (Join-Path $tmp 'kitB') $homes).Count -eq 1) 'moved kit: the next start rewrites it'
    Check ((Get-Content -LiteralPath $file -Raw) -eq ((Join-Path $tmp 'kitB') + "`r`n")) 'it names the moved kit'
} finally { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
if ($failed) { Write-Host "$failed failed"; exit 1 }
Write-Host 'all passed'
