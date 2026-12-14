# Finds the player's Longshot 4 on Linux and Steam Deck (design-longshot4-install, phase I3; the Linux twin of the
# Windows kit's scripts/longshot-find.ps1). Sourced, not run, after lib.sh. Every function only READS: no file under a
# Longshot folder is ever written (the test checks).
#
#   a launcher install: <data home>/longshot/versions/<version>/, profiles in <data home>/longshot/profiles/<id>;
#   a portable launcher: the same under <its folder>/Longshot/data;
#   a standalone folder: the program with its own builds/ and profile/.
# shellcheck shell=bash

# longshot_find_in DIR: the version folders DIR is or holds, one a line. DIR is a version or standalone folder itself,
# or a launcher's folder (the one the player named, or remembered).
longshot_find_in() {
    local dir=${1%/} v d
    [[ -n $dir && -d $dir ]] || return 0
    if longshot_program "$dir" >/dev/null; then printf '%s\n' "$dir"; return 0; fi
    for v in "$dir/versions" "$dir/data/versions" "$dir/Longshot/data/versions"; do
        for d in "$v"/*/; do
            d=${d%/}
            longshot_program "$d" >/dev/null && printf '%s\n' "$d"
        done
    done
    return 0
}

# longshot_find [REMEMBERED]: every Longshot this PC has, as '<how><TAB><folder>' lines: the remembered folder's first,
# then the launcher's. Asking the player, when there is none, is the caller's.
longshot_find() {
    local tab=$'\t'
    {
        longshot_find_in "${1-}" | sed "s/^/remembered$tab/"
        longshot_find_in "$(longshot_data_home)" | sed "s/^/launcher$tab/"
    } | awk -F '\t' '!seen[$2]++'
}

# longshot_profiles DIR: the profile folders (each with a profile.json) the version in DIR plays: the ones in
# launcher-instance.json's profiles folder, else the launcher's beside versions/; and its own portable profile/.
longshot_profiles() {
    local dir=${1%/} f root= d
    if f=$(longshot_instance "$dir"); then root=$(json_str "$f" profiles) || root=; fi
    [[ -z $root && ${dir%/*} == */versions ]] && root=${dir%/versions/*}/profiles
    if [[ -n $root ]]; then
        for d in "$root"/*/; do
            [[ -f ${d}profile.json ]] && printf '%s\n' "${d%/}"
        done
    fi
    [[ -f $dir/profile/profile.json ]] && printf '%s\n' "$dir/profile"
    return 0
}

# longshot_profile DIR: the one profile to copy from: the newest last_played (one without it was never played).
# Nothing when there is none.
longshot_profile() {
    local p at best= best_at=-1 when
    while IFS= read -r p; do
        at=0
        if when=$(json_str "$p/profile.json" last_played) && [[ -n $when ]]; then
            at=$(date -u -d "$when" +%s%N 2>/dev/null) || at=0
        fi
        if ((at > best_at)); then best=$p best_at=$at; fi
    done < <(longshot_profiles "$1")
    [[ -n $best ]] && printf '%s\n' "$best"
    return 0
}

# longshot_release_sha DIR: the SHA-256 of the released file DIR's program was fetched as (longshot_release.json's
# full.sha256), lower case. Nothing for a hand-copied program.
longshot_release_sha() {
    [[ -f $1/longshot_release.json ]] || return 0
    tr '\r\n' '  ' <"$1/longshot_release.json" |
        sed -n 's/.*"full"[[:space:]]*:[[:space:]]*{[^}]*"sha256"[[:space:]]*:[[:space:]]*"\([0-9A-Fa-f]*\)".*/\1/p' |
        tr 'A-F' 'a-f'
}

# longshot_read DIR [HOW]: one found Longshot as 'key=value' lines (pin_get reads them): version (the folder), exe,
# how, tag, sha256, platform, build (the game folder), cache, profile, game, upscalers. Fails with no program in DIR.
# platform and build are the program's own answer: empty when it cannot be run.
longshot_read() {
    local dir=${1%/} exe info platform= build= tag profile game= upscalers= f
    exe=$(longshot_program "$dir") || return 1
    if info=$(longshot_info "$exe"); then
        platform=$(longshot_info_get "$info" platform) || platform=
        build=$(longshot_info_get "$info" folder build) || build=
    fi
    tag=$(json_str "$dir/longshot_release.json" version) || tag=
    profile=$(longshot_profile "$dir")
    if [[ -n $profile ]] && game=$(json_str "$profile/profile.json" game) && [[ -n $game ]]; then
        [[ $game == /* ]] || game=$profile/$game   # (relative: the profile's)
    fi
    if f=$(longshot_instance "$dir"); then
        upscalers=$(tr '\r\n' '  ' <"$f" | sed -n 's/.*"upscalers"[[:space:]]*:[[:space:]]*\[\([^]]*\)\].*/\1/p' | tr -d ' "')
    fi
    printf '%s=%s\n' version "$dir" exe "$exe" how "${2-}" tag "$tag" sha256 "$(longshot_release_sha "$dir")" \
        platform "$platform" build "$build" cache "$(longshot_cache "$dir")" profile "$profile" game "$game" \
        upscalers "$upscalers"
}

# longshot_bases FILE: the released SHA-256s of the Linux Longshots Squadala is made from, one a line. FILE is the
# release's squadala-builders.json (its linux-x64 deltas are keyed by them) or hookshot/PIN-v4 (its bases= line).
longshot_bases() {
    local item
    [[ -f $1 ]] || return 1
    if [[ $1 == *.json ]]; then
        tr -d '\r' <"$1" | sed 's/[{,]/&\n/g' | awk '
            /"(linux|windows)-x64"[[:space:]]*:/ { linux = /"linux-x64"/ }
            linux && match($0, /"[0-9a-f]+"[[:space:]]*:/) { k = substr($0, RSTART + 1); sub(/".*/, "", k); if (length(k) == 64) print k }'
    else
        for item in $(pin_get "$1" bases); do
            [[ $item == linux-x64/*/* ]] && printf '%s\n' "${item##*/}"
        done
    fi
    return 0
}

# longshot_known DIR BASES: whether the Longshot in DIR is one Squadala is made from (BASES: longshot_bases' lines).
longshot_known() {
    local sha
    sha=$(longshot_release_sha "$1")
    [[ -n $sha ]] && grep -qxF -- "$sha" <<<"$2"
}

# longshot_select BASES: reads longshot_find's lines and prints the one line to use: a version Squadala is made from,
# newest first; else the newest of any (an unknown version's cache, profile and game file are still used). Fails
# when there is none.
longshot_select() {
    local how dir tag known best= best_tag= best_known=0
    while IFS=$'\t' read -r how dir; do
        [[ -n $dir ]] || continue
        tag=$(json_str "$dir/longshot_release.json" version) || tag=
        known=0
        longshot_known "$dir" "$1" && known=1
        if [[ -z $best ]] || ((known > best_known)) ||
            { ((known == best_known)) && [[ $(kit_version_compare "$tag" "$best_tag") == 1 ]]; }; then
            best=$how$'\t'$dir best_tag=$tag best_known=$known
        fi
    done
    [[ -n $best ]] && printf '%s\n' "$best"
}
