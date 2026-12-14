#!/usr/bin/env bash
# Picks another game file (.nup) for Squadala (the Linux twin of Tools\Choose Game File.bat): the .nup files found on
# this PC in a numbered list, or one dragged into the terminal. It runs start-squadala.sh --choose-game: the game is
# built from the one chosen, and that one is kept for the next starts. Enter alone with nothing found keeps the one
# you have. In a terminal, in the kit folder:  bash Tools/choose-game-file.sh
# Started without a terminal (a double-click) it opens one: the list needs a terminal to answer in.
here=$(cd "$(dirname "$0")" && pwd)
# (in Tools/ of a clean kit; at the top of an older one)
top=$here
[[ -f $here/scripts/start.sh ]] || top=$(cd "$here/.." && pwd)
s=$top/Squadala\ files/scripts
[[ -f $s/lib.sh ]] || s=$top/scripts
[[ -f $s/lib.sh ]] || { echo 'The kit files are missing: unzip the whole zip again.' >&2; exit 1; }
cmd=choose-game-file.sh
[[ $top == "$here" ]] || cmd=Tools/$cmd
[[ -f $top/start-squadala.sh ]] || { echo 'start-squadala.sh is missing beside the Tools folder: unzip the whole zip again.' >&2; exit 1; }
if ! [[ -t 0 && -t 1 ]]; then
    KIT=$(dirname "$s")
    . "$s/lib.sh"
    kit_open_terminal "$0" "$@" && exit 0
    kit_dialog 'Choosing a game file needs a terminal: open one in the kit folder and type:  bash '"$cmd"
    echo 'Choosing a game file needs a terminal: open one in the kit folder and type:  bash '"$cmd" >&2
    exit 1
fi
exec bash "$top/start-squadala.sh" --choose-game "$@"
