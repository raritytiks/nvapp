#!/bin/bash
# Rules for the files in this repository. Checks everything that git tracks.
set -uo pipefail
cd "$(git rev-parse --show-toplevel)"
bad=0
report() { echo "::error::$1"; bad=1; }

while IFS= read -r -d '' entry; do
    mode=${entry%% *} file=${entry#*$'\t'}
    case $mode in
        120000) report "$file: links are not allowed"; continue ;;
        160000) report "$file: submodules are not allowed"; continue ;;
    esac
    type=$(file --brief --mime-type -- "$file")
    case $type:$file in
        text/*:* | image/svg+xml:*.svg | application/json:* | application/javascript:* | inode/x-empty:*) ;;
        image/png:docs/*.png)
            # Cameras and drawing programs leave names and places in these
            grep -qaE 'tEXt|iTXt|zTXt|eXIf' -- "$file" && report "$file: remove the metadata from this picture" ;;
        *) report "$file: $type, only text, SVG and PNG pictures in docs/ are allowed" ;;
    esac
    [ "$(stat -c %s -- "$file")" -le 1500000 ] || report "$file: larger than 1.5 MB"
done < <(git ls-files --stage -z)

# git grep: 0 found something, 1 found nothing, more is an error
search() {
    local message=$1 found status
    shift
    found=$(git grep -nI "$@" -- . ':!.github/check-files.sh'); status=$?
    [ $status -le 1 ] || { report "the search for this rule failed: $message"; return; }
    [ $status -eq 1 ] || report "$message: $(cut -c1-200 <<<"$found" | head -5 | tr '\n' ' ')"
}
export LC_ALL=C.UTF-8
search "home folder of a person" -E '/(home|Users)/[A-Za-z0-9]'
search "Steam ID of a person" -E '7656119[0-9]{10}'
search "invisible characters, they can hide code" -P '[\x{200B}-\x{200F}\x{202A}-\x{202E}\x{2060}-\x{2069}\x{FEFF}]'

[ $bad -eq 0 ] && echo "All files follow the rules."
exit $bad
