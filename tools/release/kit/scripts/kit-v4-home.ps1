# The kit's place for the game's start merge on Longshot v4 (fix-519 3.3 item 2; design-longshot4-p4 2.9 P-B "Kit writer").
# On v4 the game folder changes with the mods (the builder's folder for each set of mods), so the module's one home is
# <version>\squadala\ (design-longshot4-install section 3), and the start merge the module runs at every game start
# (P-B) looks FIRST for <version>\squadala\coop-kit.txt: one line, the kit's folder (the one that holds
# tools\puppet_pack\merge_tables.py and hookshot\tools\python\python.exe, hos_coop_mods.h hos_coop_mods_kit_file).
# Start Squadala writes it at every start, so a kit moved or unzipped again is found at the next start.
#
# The module homes come from kit-paths.ps1 Get-KitV4ModuleHomes (the one v4 path set, design-longshot4-install I1b).
# Tests: tools/release/tests/kit_v4_home_test.ps1.

# Writes coop-kit.txt (the kit's full folder, one line) in each module home whose file does not say it already.
# Returns the files written. Never throws: a home it cannot write is left (the module then looks further, as v3).
function Write-KitCoopKitFile([string]$Kit, [string[]]$Homes) {
    $written = @()
    if (-not $Kit) { return $written }
    $line = [System.IO.Path]::GetFullPath($Kit).TrimEnd('\')
    $utf8 = [System.Text.UTF8Encoding]::new($false)
    foreach ($h in @($Homes)) {
        if (-not $h) { continue }
        $file = Join-Path $h 'coop-kit.txt'
        try {
            if (Test-Path -LiteralPath $file -PathType Leaf) {
                $old = [System.IO.File]::ReadAllText($file, $utf8)
                if ($old -eq "$line`r`n") { continue }
            }
            $tmp = "$file.tmp"
            [System.IO.File]::WriteAllText($tmp, "$line`r`n", $utf8)
            Move-Item -LiteralPath $tmp -Destination $file -Force
            $written += $file
        } catch {
            Remove-Item -LiteralPath "$file.tmp" -Force -ErrorAction SilentlyContinue
        }
    }
    return $written
}
