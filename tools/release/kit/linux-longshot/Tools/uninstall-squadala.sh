#!/usr/bin/env bash
# Removes Squadala from this PC (the Linux twin of Tools\Uninstall Squadala.bat): its folder (~/.local/share/squadala,
# or where SQUADALA_HOME or the start put it) with its game, program and settings, and its menu entry. It asks first, and
# asks whether to keep your saves (Enter keeps them). Your own Longshot, the builder cache and this kit folder are never
# touched (delete the kit folder yourself). Close the game first. In a terminal, in the kit folder:
#   bash Tools/uninstall-squadala.sh            (--saves keep|delete and --yes: no questions)
# Started without a terminal (a double-click) it opens one when it has something to ask. The work is scripts/uninstall.sh.
here=$(cd "$(dirname "$0")" && pwd)
# (in Tools/ of a clean kit; at the top of an older one)
top=$here
[[ -f $here/scripts/start.sh ]] || top=$(cd "$here/.." && pwd)
s=$top/Squadala\ files/scripts
[[ -f $s/lib.sh ]] || s=$top/scripts
[[ -f $s/lib.sh ]] || { echo 'The kit files are missing: unzip the whole zip again.' >&2; exit 1; }
exec bash "$s/uninstall.sh" "$@"
