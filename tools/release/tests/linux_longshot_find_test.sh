#!/usr/bin/env bash
# Tests for finding the player's Longshot 4 on Linux (tools/release/kit/linux-longshot/scripts/longshot-find.sh and
# lib.sh), on fake Longshot trees with a stand-in program that answers 'info --output text'. No network, no game.
#   bash tools/release/tests/linux_longshot_find_test.sh
set -u
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
release=$(dirname "$here")
repo=$(dirname "$(dirname "$release")")
scripts=$release/kit/linux-longshot/scripts
. "$scripts/lib.sh"
. "$scripts/longshot-find.sh"
failed=0
check() {  # check "what" command...
    local what=$1
    shift
    if "$@"; then echo "ok   $what"; else echo "FAIL $what"; failed=$((failed + 1)); fi
}
eq() { [[ $1 == "$2" ]] || { echo "     got:  $1"; echo "     want: $2"; return 1; }; }
get() { printf '%s\n' "$1" | sed -n "s/^$2=//p"; }

tmp=$(mktemp -d "${TMPDIR:-/tmp}/oot-coop-find-test-XXXXXX")
trap '[ -n "${KEEP_TMP-}" ] || rm -rf "$tmp"' EXIT
root="$tmp/a player"   # (a space in the path)
export HOME="$root/home"
unset XDG_DATA_HOME XDG_CACHE_HOME
mkdir -p "$HOME"

base=$(printf 'ab%.0s' {1..32})
other=$(printf 'cd%.0s' {1..32})
# A version or standalone folder: the stand-in program and, with a TAG, longshot_release.json.
new_version() {  # DIR TAG SHA
    mkdir -p "$1"
    cat >"$1/Longshot" <<'STUB'
#!/usr/bin/env bash
[[ "$*" == 'info --output text' ]] || exit 2
dir=$(cd "$(dirname "$0")" && pwd)
printf '{\n  "build": {\n    "builder": null,\n    "folder": "%s/builds/default",\n    "present": false\n  },\n  "platform": "linux-x64",\n  "program": "%s",\n  "version": {\n    "tag": null\n  }\n}\n' "$dir" "$0"
STUB
    chmod +x "$1/Longshot"
    [[ -z $2 ]] && return 0
    printf '{"v":1,"version":"%s","platform":"linux-x64","full":{"name":"longshot-builder-%s-linux-x64","size":1,"sha256":"%s"},"program":"Longshot","stamps":{}}\n' \
        "$2" "$2" "$3" >"$1/longshot_release.json"
}
new_profile() {  # DIR GAME LAST_PLAYED
    mkdir -p "$1"
    printf '{\n  "v": 1,\n  "name": "p",\n  "last_played": "%s",\n  "game": "%s"\n}\n' "$3" "$2" >"$1/profile.json"
}
tree() { find "$1" -printf '%p|%y|%s|%T@\n' | LC_ALL=C sort; }

# --- None ------------------------------------------------------------------------------------------------------
check 'no Longshot: nothing found, nothing selected' eq "$(longshot_find)$(longshot_find | longshot_select "$base")" ''
check 'no Longshot: select fails' bash -c '. "$1/lib.sh"; . "$1/longshot-find.sh"; ! longshot_select x </dev/null' _ "$scripts"

# --- A launcher install ------------------------------------------------------------------------------------------
data=$HOME/.local/share/longshot
v400=$data/versions/4.0.0
new_version "$v400" v4.0.0 "$base"
new_profile "$data/profiles/default" /games/oot.nup '2026-11-01T10:00:00.0000000Z'
new_profile "$data/profiles/p-1" game.nup '2026-11-24T21:04:00Z'
new_profile "$data/profiles/p-never" /never.nup ''
before=$(tree "$data")
found=$(longshot_find)
got=$(longshot_read "$v400" launcher)
check 'launcher: the one version found' eq "$found" "launcher"$'\t'"$v400"
check 'launcher: tag and released SHA-256' eq "$(get "$got" tag) $(get "$got" sha256)" "v4.0.0 $base"
check 'launcher: platform and build folder are the program'\''s answer' eq "$(get "$got" platform) $(get "$got" build)" "linux-x64 $v400/builds/default"
check 'launcher: newest last_played; a relative game path is the profile'\''s' eq "$(get "$got" profile)|$(get "$got" game)" "$data/profiles/p-1|$data/profiles/p-1/game.nup"
check 'no XDG_CACHE_HOME: ~/.cache/longshot/longshot-builder' eq "$(get "$got" cache)" "$HOME/.cache/longshot/longshot-builder"
check 'XDG_CACHE_HOME set: the cache is under it' eq "$(XDG_CACHE_HOME=$root/xc longshot_cache "$v400")" "$root/xc/longshot/longshot-builder"
check 'XDG_CACHE_HOME relative: ignored' eq "$(XDG_CACHE_HOME=xc longshot_cache "$v400")" "$HOME/.cache/longshot/longshot-builder"
check 'nothing written under the Longshot folder' eq "$(tree "$data")" "$before"

# --- launcher-instance.json: a moved cache and profiles -----------------------------------------------------------
moved="$root/moved disk"
new_profile "$moved/profiles/default" /m/oot.nup '2026-12-01T00:00:00Z'
printf '{\n  "format": 1,\n  "profiles": "%s",\n  "cache": "%s",\n  "upscalers": [\n    "dlss",\n    "fsr4"\n  ]\n}\n' \
    "$moved/profiles" "$moved/cache dir" >"$v400/launcher-instance.json"
got=$(longshot_read "$v400" launcher)
check 'launcher-instance.json: its cache as written, its profiles, its upscalers' eq \
    "$(get "$got" cache)|$(get "$got" game)|$(get "$got" upscalers)" "$moved/cache dir|/m/oot.nup|dlss,fsr4"
rm "$v400/launcher-instance.json"

# --- Two versions and the known base --------------------------------------------------------------------------
new_version "$data/versions/4.1.0" v4.1.0 "$other"
check 'two versions: the one Squadala is made from' eq "$(longshot_find | longshot_select "$base")" "launcher"$'\t'"$v400"
check 'no known base: the newest' eq "$(longshot_find | longshot_select "$(printf 'ef%.0s' {1..32})")" "launcher"$'\t'"$data/versions/4.1.0"
check 'remembered folder first, listed once' eq "$(longshot_find "$v400" | head -n1) $(longshot_find "$v400" | wc -l | tr -d ' ')" "remembered"$'\t'"$v400 2"

# --- A portable launcher ----------------------------------------------------------------------------------------
port="$root/portable"
pv=$port/Longshot/data/versions/4.0.0
new_version "$pv" v4.0.0 "$base"
new_profile "$port/Longshot/data/profiles/default" /p/oot.nup ''
got=$(longshot_read "$pv" remembered)
check 'portable launcher: found from its folder' eq "$(longshot_find_in "$port")" "$pv"
check 'portable launcher: Longshot/cache/longshot-builder and its profiles' eq "$(get "$got" cache)|$(get "$got" game)" "$port/Longshot/cache/longshot-builder|/p/oot.nup"

# --- A standalone folder ----------------------------------------------------------------------------------------
sa="$root/Standalone"
new_version "$sa" '' ''
new_profile "$sa/profile" /s/oot.nup ''
mkdir -p "$sa/builds" "$sa/cache"
check 'standalone, empty cache/: the per-user cache' eq "$(longshot_cache "$sa")" "$HOME/.cache/longshot/longshot-builder"
: >"$sa/cache/x"
got=$(longshot_read "$sa" asked)
check 'standalone: its own cache/ and profile/' eq "$(get "$got" cache)|$(get "$got" profile)" "$sa/cache|$sa/profile"
check 'no longshot_release.json: found, unknown version' eq "$(get "$got" tag)$(get "$got" sha256)|$(get "$got" exe)" "|$sa/Longshot"
check 'unknown version: not a base' bash -c '. "$1/lib.sh"; . "$1/longshot-find.sh"; ! longshot_known "$2" "$3"' _ "$scripts" "$sa" "$base"
printf '#!/usr/bin/env bash\nexit 1\n' >"$sa/Longshot"
got=$(longshot_read "$sa" asked)
check 'a program that does not answer info: still found, no platform or build folder' eq "$(get "$got" platform)$(get "$got" build)|$(get "$got" exe)" "|$sa/Longshot"

# --- The known base is read, never copied -----------------------------------------------------------------------
# PIN-v4 lists every linux-x64 base it makes a delta from: the pinned tag's first (the CI reuse base), then older
# releases kept so their players still get a delta (v4.1.0, then v4.0.0). One SHA-256 a line, in PIN order.
pinned=$(longshot_bases "$repo/hookshot/PIN-v4")
pin_tag=$(pin_get "$repo/hookshot/PIN-v4" tag)
pin_linux=$(for item in $(pin_get "$repo/hookshot/PIN-v4" bases); do [[ $item == linux-x64/* ]] && printf '%s\n' "$item"; done)
check 'PIN-v4: its linux-x64 bases, one SHA-256 a line, in PIN order' eq "$pinned" "$(printf '%s\n' "$pin_linux" | sed 's#.*/##')"
check 'PIN-v4: every linux-x64 base is a SHA-256' eq "$(printf '%s\n' "$pinned" | grep -cvxE '[0-9a-f]{64}')" 0
check 'PIN-v4: the pinned tag is the first linux-x64 base' eq "$(printf '%s\n' "$pin_linux" | head -n1 | cut -d/ -f2)" "$pin_tag"
cat >"$tmp/squadala-builders.json" <<JSON
{
 "platforms": {
  "linux-x64": {
   "deltas": {
    "$base": { "base": "v4.0.0", "sha256": "$other" }
   },
   "full": { "sha256": "$other" }
  },
  "windows-x64": {
   "deltas": {
    "$other": { "base": "v4.0.0" }
   }
  }
 },
 "v": 1
}
JSON
check 'squadala-builders.json: the linux-x64 deltas'\'' bases only' eq "$(longshot_bases "$tmp/squadala-builders.json")" "$base"

((failed == 0)) && { echo 'all passed'; exit 0; }
echo "$failed failed"
exit 1
