# Tests for fix-v4-restart-runset (patch-v4 0032 coop-v4-run-keep, kit part): a v4 game's run values go in
# LONGSHOT_KEEP too, with LONGSHOT_KEEP_BASE from its profile's settings.toml, so they outlive Longshot's own restart
# (the builder drops LONGSHOT_SET alone) and a change the player saves in the game wins (Start-KitV4Play,
# Get-KitV4KeepBase, Get-KitV4SettingsValue in kit-paths.ps1; Get-KitV4LocalSet, Get-KitLocalPlayerShape in local-coop.ps1).
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\release\tests\kit_v4_keep_test.ps1
# Exits 1 when a check fails.
$ErrorActionPreference = 'Stop'
$scripts = Join-Path (Split-Path -Parent $PSScriptRoot) 'kit\scripts'
. (Join-Path $scripts 'local-coop.ps1')   # (dot-sources kit-paths.ps1)

$failed = 0
function Check([bool]$Ok, [string]$What) {
    if ($Ok) { Write-Host "ok   $What" } else { Write-Host "FAIL $What"; $script:failed++ }
}
foreach ($f in 'Get-KitV4SettingsValue', 'Get-KitV4KeepBase') {
    if (-not (Get-Command $f -ErrorAction SilentlyContinue)) { Write-Host "FAIL $f is missing (kit-paths.ps1)"; exit 1 }
}

$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ('oot-coop-v4keep-' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$had = @{ LONGSHOT_SET = $env:LONGSHOT_SET; LONGSHOT_KEEP = $env:LONGSHOT_KEEP; LONGSHOT_KEEP_BASE = $env:LONGSHOT_KEEP_BASE }
try {
    New-Item -ItemType Directory -Force -Path (Join-Path $tmp 'profile\settings') | Out-Null
    $settings = Join-Path $tmp 'profile\settings\settings.toml'
    $toml = "# The game writes this file`n[""system/graphics""]`noutput_res = ""2560x1440""   # the player's`nfullscreen = true`n" +
        "fullscreen_mode = ""Borderless""`nfullscreen_monitor_id = ""DISPLAY2""`n`n[""system/fov""]`nfield_of_view = 110`n`n[""system/skip-title""]`n"
    [System.IO.File]::WriteAllText($settings, $toml, (New-Object System.Text.UTF8Encoding($false)))

    # --- the file's values as it writes them; none for a line it does not have
    Check ((Get-KitV4SettingsValue $toml 'system/graphics' 'output_res') -eq '"2560x1440"') 'value: a text, quoted, comment left out'
    Check ((Get-KitV4SettingsValue $toml 'system/graphics' 'fullscreen') -eq 'true') 'value: a toggle'
    Check ((Get-KitV4SettingsValue $toml 'system/fov' 'field_of_view') -eq '110') 'value: a number'
    Check ((Get-KitV4SettingsValue $toml 'system/graphics' 'frame_rate_cap') -eq '') 'value: no line'
    Check ((Get-KitV4SettingsValue $toml 'system/fov' 'output_res') -eq '') 'value: another table''s key is not this one''s'
    Check ((Get-KitV4SettingsValue '' 'system/fov' 'field_of_view') -eq '') 'value: no file'

    # --- the base: each entry's mod:key with the file's value, empty for no line
    $base = Get-KitV4KeepBase @('system/graphics:output_res=960x1080', 'system/skip-title:skip_title_screen=0', 'system/fov:field_of_view=150') $settings
    Check ($base -eq 'system/graphics:output_res="2560x1440",system/skip-title:skip_title_screen=,system/fov:field_of_view=110') "base: $base"
    Check ((Get-KitV4KeepBase @('system/graphics:fullscreen=0') (Join-Path $tmp 'none.toml')) -eq 'system/graphics:fullscreen=') 'base: no settings.toml: no line'
    # (the Fullscreen monitor has no line of its own: its base is its id line's, as the game holds it, Schema::device)
    Check ((Get-KitV4KeepBase @('system/graphics:fullscreen_monitor=0') $settings) -eq 'system/graphics:fullscreen_monitor="DISPLAY2"') 'base: a monitor by its id line'
    Check ((Get-KitV4KeepBase @('system/audio:output_device=0') $settings) -eq 'system/audio:output_device=') 'base: an output device by its id line, none here'

    # --- Start-KitV4Play: the whole run list in LONGSHOT_KEEP for the start, keep: entries there alone; put back after
    function Sync-KitV4OriginalGame { '' }
    $script:seen = @()
    $script:KitV4PlayRun = { param($prog, $a, $run) $script:seen += , @(@($a), "$env:LONGSHOT_KEEP", "$env:LONGSHOT_KEEP_BASE"); [pscustomobject]@{ Id = 1 } }
    $l = [pscustomobject]@{ Program = 'Longshot.exe'; Profile = (Join-Path $tmp 'profile'); RunLog = (Join-Path $tmp 'profile\squadala-run.log')
        Settings = $settings; Version = $tmp; Cache = ''; ModuleHome = '' }
    $env:LONGSHOT_SET = 'system/skip-title:skip_title_screen=0,system/fov:field_of_view=150,system/graphics:output_res=960x1080'
    Remove-Item Env:LONGSHOT_KEEP, Env:LONGSHOT_KEEP_BASE -ErrorAction SilentlyContinue
    [void](Start-KitV4Play $l (Get-KitV4LocalSet 2 30 -Full))
    $args0, $keep, $kbase = $script:seen[-1]
    $sets = @(); for ($i = 0; $i -lt $args0.Count - 1; $i++) { if ($args0[$i] -eq '--set') { $sets += $args0[$i + 1] } }
    Check (-not ($sets -match '^keep:') -and ($sets -contains 'system/graphics:fullscreen=0') -and ($sets -contains 'system/graphics:output_res=960x1080')) "play: --set as before, no keep: entry [$($sets -join ',')]"
    $kl = @($keep -split ',')
    Check (($kl -contains 'system/graphics:fullscreen=1') -and -not ($kl -contains 'system/graphics:fullscreen=0')) "keep: the restart's full screen over the first start's [$keep]"
    foreach ($e in 'system/skip-title:skip_title_screen=0', 'system/fov:field_of_view=150', 'system/graphics:output_res=960x1080',
        'system/graphics:fullscreen_mode=1', 'system/graphics:fullscreen_monitor=0', 'system/controls:mouse_camera=2', 'system/graphics:frame_rate_cap=-1') {
        Check ($kl -contains $e) "keep: $e"
    }
    Check ((@($kbase -split ',') -contains 'system/graphics:fullscreen=true') -and (@($kbase -split ',') -contains 'system/graphics:output_res="2560x1440"') -and (@($kbase -split ',') -contains 'system/graphics:fullscreen_monitor="DISPLAY2"')) "keep base: from the profile's file [$kbase]"
    Check (@($kl).Count -eq @($kbase -split ',').Count) 'keep base: one entry each'
    Check ($null -eq $env:LONGSHOT_KEEP -and $null -eq $env:LONGSHOT_KEEP_BASE) 'keep: this start''s environment alone'

    # --- the kit's own LONGSHOT_SET with no --set: the same list kept
    [void](Start-KitV4Play $l)
    Check ($script:seen[-1][1] -eq $env:LONGSHOT_SET) "keep: LONGSHOT_SET alone kept [$($script:seen[-1][1])]"

    # --- one game alone: no run values, nothing kept
    Remove-Item Env:LONGSHOT_SET -ErrorAction SilentlyContinue
    [void](Start-KitV4Play $l)
    Check ($script:seen[-1][1] -eq '' -and $script:seen[-1][2] -eq '') 'solo: nothing kept'

    # --- the window's place: a slot's rect, x,y,w,h, as an environment switch the run puts back
    $lay = @{ Rects = @(@(0, 0, 960, 1040), @(960, 0, 960, 1040)); Clients = @(@(944, 1001), @(944, 1001)); Dpi = 96; Dpis = @(96, 96)
        Frames = @(@(8, 31, 8, 8), @(8, 31, 8, 8)); Full = @($false, $false) }
    $sh = Get-KitLocalPlayerShape $lay 2 $tmp
    Check ($sh['HOS_COOP_WINDOW_RECT'] -eq '960,0,960,1040') "rect: player 2's slot [$($sh['HOS_COOP_WINDOW_RECT'])]"
    Check ($script:KitLocalRunKeys -contains 'HOS_COOP_WINDOW_RECT') 'rect: put back after the starts'
    Check (-not (Get-KitLocalPlayerShape @{ Rects = @($null, $null) } 1 $tmp).ContainsKey('HOS_COOP_WINDOW_RECT')) 'rect: free layout: none'
    Check (-not ((Get-KitV4LocalSet 2 0) -match '^keep:')) 'local set: a shared slot keeps the first start''s window'
} finally {
    foreach ($k in $had.Keys) { if ($null -eq $had[$k]) { Remove-Item "Env:$k" -ErrorAction SilentlyContinue } else { Set-Item "Env:$k" $had[$k] } }
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
if ($failed) { Write-Host "$failed failed"; exit 1 }
Write-Host 'all kit v4 keep checks passed'
