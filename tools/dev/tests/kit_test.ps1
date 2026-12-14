# tools/dev/tests/kit_test.ps1: tools/dev/kit.ps1's refusals and its stamping, on a fake repo, build dir, ninja and gh
# (no compiler, no network, no kit made). Row dev-speed-11.
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\dev\tests\kit_test.ps1
# Exit 0 = every case passed.
$ErrorActionPreference = 'Stop'
$kit = (Resolve-Path (Join-Path $PSScriptRoot '..\kit.ps1')).Path
$slotPy = (Resolve-Path (Join-Path $PSScriptRoot '..\version_slot.py')).Path
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $kit)))
$py = Join-Path $root 'tools-venv\Scripts\python.exe'; if (-not (Test-Path $py)) { $py = 'python' }
$t = Join-Path ([IO.Path]::GetTempPath()) ("kit-test-" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$repo = Join-Path $t 'wt-kittest'; $build = Join-Path $t 'build'; $out = Join-Path $t 'out'
$fail = New-Object System.Collections.Generic.List[string]
$CRLF = [string][char]13 + [char]10
function Check([string]$name, [bool]$ok, [string]$detail = '') { if ($ok) { Write-Host "ok   $name" } else { Write-Host "FAIL $name $detail"; $fail.Add($name) } }
function Invoke-RepoGit { & git.exe -C $repo @args 2>&1 | Out-Null; if ($LASTEXITCODE) { throw "git $args failed" } }
function Slot([string]$text) {   # a fake binary with a co-op version slot (coop/version.hpp)
    $b = New-Object byte[] 600
    $s = [Text.Encoding]::ASCII.GetBytes('@@COOP-VERSION-SLOT@@' + $text)
    [Array]::Copy($s, 0, $b, 200, $s.Length)
    return , $b
}
function Write-Cmd([string]$path, [string[]]$lines) { [IO.File]::WriteAllText($path, ((@('@echo off') + $lines) -join $CRLF) + $CRLF) }
function Run-Kit([string[]]$kitArgs) {
    $o = & powershell -NoProfile -ExecutionPolicy Bypass -File $kit -Worktree $repo -BuildDir $build -OutRoot $out -Python $py @kitArgs 2>&1 | Out-String
    return @{ code = $LASTEXITCODE; out = $o }
}
try {
    New-Item -ItemType Directory -Force $repo, (Join-Path $build 'hookshot'), (Join-Path $build 'server') | Out-Null
    Invoke-RepoGit init -q
    Set-Content -LiteralPath (Join-Path $repo 'a.txt') '1'
    Invoke-RepoGit add a.txt; Invoke-RepoGit -c user.name=t -c user.email=t@example.invalid commit -q -m A
    $a = "$(& git -C $repo rev-parse HEAD)".Trim()
    Set-Content -LiteralPath (Join-Path $repo 'a.txt') '2'
    Invoke-RepoGit -c user.name=t -c user.email=t@example.invalid commit -q -a -m B
    $b = "$(& git -C $repo rev-parse HEAD)".Trim()
    Invoke-RepoGit checkout -q --detach $a
    [IO.File]::WriteAllBytes((Join-Path $build 'hookshot\hookshot_coop.dll'), (Slot 'v1.0.0-1-gabc'))
    [IO.File]::WriteAllBytes((Join-Path $build 'server\coop_server.exe'), (Slot 'v1.0.0-1-gabc'))
    [IO.File]::WriteAllText((Join-Path $build 'build.ninja'), 'rule x' + $CRLF + '  command = x' + $CRLF)
    [IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), '')
    $nOk = Join-Path $t 'ninja-ok.cmd'; Write-Cmd $nOk @('echo ninja: Entering directory', 'echo [0/1] co-op version (git describe)')
    $nOld = Join-Path $t 'ninja-old.cmd'; Write-Cmd $nOld @('echo [1/2] Building CXX object a.obj', 'echo [2/2] Linking CXX shared module hookshot_coop.dll')
    $ghNone = Join-Path $t 'gh-none.ps1'; [IO.File]::WriteAllText($ghNone, 'Write-Output ''{"total_count":0,"artifacts":[]}''; exit 0')

    $r = Run-Kit @('-Candidate', $b, '-Ninja', $nOk, '-Gh', $ghNone)
    Check 'tree mismatch refused (exit 2, names dev-build.ps1)' ($r.code -eq 2 -and $r.out -match 'another code tree' -and $r.out -match 'dev-build\.ps1 -Ref') $r.out

    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOld, '-Gh', $ghNone)
    Check 'stale outputs refused (exit 2: ninja has work)' ($r.code -eq 2 -and $r.out -match 'older than' -and $r.out -match '2 steps') $r.out

    # CMake's version step as build.ninja has it: in the check copy it writes no version.cpp, else a dry run (no restat)
    # would read every finished build as stale
    $nGen = Join-Path $t 'ninja-gen.cmd'
    Write-Cmd $nGen @('findstr /R /C:"version\.cpp.*CUSTOM_COMMAND" "%~2\.kit-check.ninja" >nul && (echo [1/1] Building CXX object version.cpp.obj) || echo ninja: no work to do.')
    $gen = 'build coop\CMakeFiles\coop_version_text coop\coop_version\version.cpp | ${cmake_ninja_workdir}coop\CMakeFiles\coop_version_text ${cmake_ninja_workdir}coop\coop_version\version.cpp: CUSTOM_COMMAND'
    [IO.File]::WriteAllText((Join-Path $build 'build.ninja'), $gen + $CRLF)
    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nGen, '-Gh', $ghNone, '-NoLinux', '-WhatIf')
    Check 'the version step alone does not make outputs stale' ($r.code -eq 0 -and $r.out -match 'outputs current: yes') $r.out

    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghNone)
    Check 'missing Linux artifact (exit 3, nothing made)' ($r.code -eq 3 -and $r.out -match 'no artifact hookshot-linux' -and -not (Test-Path $out)) $r.out

    $ghFork = Join-Path $t 'gh-fork.ps1'; [IO.File]::WriteAllText($ghFork, 'Write-Output ''{"artifacts":[{"expired":false,"created_at":"2026-01-02","workflow_run":{"id":7,"repository_id":1,"head_repository_id":2,"head_branch":"dev"}}]}''; exit 0')   # (.ps1: a .cmd cuts the URL at its &)
    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghFork, '-WhatIf')
    Check 'a fork run''s artifact is never taken (exit 3)' ($r.code -eq 3 -and $r.out -match 'linux:   NONE: no artifact') $r.out
    $ghOwn = Join-Path $t 'gh-own.ps1'; [IO.File]::WriteAllText($ghOwn, 'Write-Output ''{"artifacts":[{"expired":false,"created_at":"2026-01-02","workflow_run":{"id":7,"repository_id":1,"head_repository_id":1,"head_branch":"dev"}}]}''; exit 0')
    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghOwn, '-WhatIf')
    Check 'this repo''s own run''s artifact is taken (exit 0)' ($r.code -eq 0 -and $r.out -match 'artifact of run 7 ') $r.out

    foreach ($case in @(@('CMAKE_HOME_DIRECTORY:INTERNAL=C:/elsewhere', 'configured from', 'a build folder of another source folder'),
                        @('COOP_DEBUG_PANELS:BOOL=ON', 'COOP_DEBUG_PANELS', 'a build with the debug panels'))) {
        [IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), $case[0] + $CRLF)
        $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghNone, '-NoLinux', '-WhatIf')
        Check "$($case[2]) refused (exit 2)" ($r.code -eq 2 -and $r.out -match $case[1]) $r.out
    }
    [IO.File]::WriteAllText((Join-Path $build 'CMakeCache.txt'), 'CMAKE_HOME_DIRECTORY:INTERNAL=' + ($repo -replace '\\', '/') + $CRLF)

    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghNone, '-WhatIf')
    Check '-WhatIf prints the plan, exit as the run would (3)' ($r.code -eq 3 -and $r.out -match 'PLAN kit dev-' -and $r.out -match 'KIT PLAN' -and $r.out -match 'compiles: none' -and -not (Test-Path $out)) $r.out

    $r = Run-Kit @('-Candidate', $b, '-Ninja', $nOk, '-Gh', $ghNone, '-WhatIf')
    Check '-WhatIf on a refused candidate still prints the plan (exit 2)' ($r.code -eq 2 -and $r.out -match 'REFUSED' -and $r.out -match 'KIT PLAN') $r.out

    $lockPath = Join-Path $root 'build-dev-wt-kittest.lock'
    $held = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None')
    try { $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghNone) } finally { $held.Dispose(); Remove-Item -LiteralPath $lockPath -Force -ErrorAction SilentlyContinue }
    Check 'a build holding build-dev''s lock: exit 5' ($r.code -eq 5 -and $r.out -match 'a build runs') $r.out

    # -Tag: the staged copies are stamped, build-dev's files are not; make_kit_hookshot.ps1 is missing in the fake repo (exit 4)
    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghNone, '-NoLinux', '-Tag', 'v1.2.3')
    $staged = Join-Path $out 'bin\windows\hookshot_coop.dll'
    $sv = if (Test-Path $staged) { "$(& $py -B $slotPy read $staged)".Trim() } else { '' }
    $bv = "$(& $py -B $slotPy read (Join-Path $build 'hookshot\hookshot_coop.dll'))".Trim()
    Check '-Tag stamps the staged dll, not build-dev''s' ($sv -eq 'v1.2.3' -and $bv -eq 'v1.0.0-1-gabc' -and $r.out -match "stamped 'v1.2.3' in 2 binaries") "staged '$sv' build '$bv' $($r.out)"
    Check 'a kit script failing: exit 4, kit.json written' ($r.code -eq 4 -and (Test-Path (Join-Path $out 'kit.json'))) $r.out

    # a re-run replaces its own folder; a folder that is not a kit.ps1 folder is never touched
    Remove-Item -LiteralPath (Join-Path $out 'kit.json') -Force
    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghNone, '-NoLinux')
    Check 'an out folder without kit.json is not touched (exit 1)' ($r.code -eq 1 -and $r.out -match 'not touching it' -and (Test-Path $staged)) $r.out
    Remove-Item -LiteralPath $out -Recurse -Force

    [IO.File]::WriteAllBytes((Join-Path $build 'server\coop_server.exe'), (New-Object byte[] 300))
    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghNone, '-NoLinux', '-Tag', 'v1.2.3')
    Check '-Tag on outputs without a version slot refused (exit 2)' ($r.code -eq 2 -and $r.out -match 'no co-op version slot') $r.out

    # make_kit_hookshot.ps1 reads the build's options (enemy forms) for a staged module too
    . (Join-Path (Split-Path -Parent (Split-Path -Parent $kit)) 'release\kit_pack.ps1')
    $stagedDll = Join-Path $out 'bin\windows\hookshot_coop.dll'
    Check 'a staged module takes -BuildDir''s CMakeCache' ((Find-KitBuildCache $stagedDll $build) -eq (Join-Path $build 'CMakeCache.txt'))
    Check 'a module in its build takes that build''s CMakeCache' ((Find-KitBuildCache (Join-Path $build 'hookshot\hookshot_coop.dll') $t) -eq (Join-Path $build 'CMakeCache.txt'))
    $shText = Join-Path $t 'licences.txt'
    Write-KitShellText $shText @('A:PATH=/mnt/c/a b', 'B:PATH=/mnt/c/b')
    Check 'the Linux kit''s licence CMakeCache has LF ends only' ([IO.File]::ReadAllText($shText) -ceq ("A:PATH=/mnt/c/a b" + [char]10 + "B:PATH=/mnt/c/b" + [char]10))

    Set-Content -LiteralPath (Join-Path $repo 'a.txt') 'dirty'
    $r = Run-Kit @('-Candidate', $a, '-Ninja', $nOk, '-Gh', $ghNone, '-NoLinux')
    Check 'uncommitted changes in the worktree refused (exit 2)' ($r.code -eq 2 -and $r.out -match 'uncommitted changes') $r.out
} finally {
    Remove-Item -LiteralPath $t -Recurse -Force -ErrorAction SilentlyContinue
}
if ($fail.Count) { Write-Host "KIT TEST FAIL ($($fail.Count)): $($fail -join '; ')"; exit 1 }
Write-Host 'KIT TEST PASS (tree mismatch, stale outputs, missing artifact exit 3, -WhatIf plan, lock exit 5, -Tag stamps staged copies only, kit script exit 4, foreign out folder, no slot, dirty worktree)'
exit 0
