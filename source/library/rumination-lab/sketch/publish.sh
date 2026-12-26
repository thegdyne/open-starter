#!/usr/bin/env bash
# Puts what a sketch loads on two small branches, and points the sketches here at them. jsDelivr, which serves it, takes nothing from a
# commit over 50 MB, and the whole repo is 74. Run it after build.sh, when sketches should get a newer library; then commit them.
# The vintage pictures are packed tighter on the way (pip install pyoxipng), with every pixel the same.
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
lab=source/library/rumination-lab
from=$(git rev-parse --short HEAD)

# A branch with only these files, as they are in $1.
publish() {
    local tree=$1 branch=$2 index
    index=$(mktemp -u)
    (cd "$tree" && find . -type f | sed 's|^\./||' | sort) | while read -r file; do
        printf '100644 %s\t%s/%s\n' "$(git hash-object -w "$tree/$file")" "$lab" "$file"
    done | GIT_INDEX_FILE=$index git update-index --index-info
    local made before commit
    made=$(GIT_INDEX_FILE=$index git write-tree)
    rm -f "$index"
    # Each on top of the last, so older sketches keep the commit they name.
    before=$(git ls-remote origin "refs/heads/$branch" | cut -f1)
    if [ -n "$before" ]; then
        git fetch -q origin "$branch"
        if [ "$(git rev-parse "$before^{tree}")" = "$made" ]; then echo "$before"; return; fi
    fi
    commit=$(git commit-tree "$made" ${before:+-p "$before"} -m "What sketches load, from $from [skip ci]")
    git push -q origin "$commit:refs/heads/$branch" >&2
    echo "$commit"
}

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/parts" "$work/vintage/vintage"
cp -R "$lab/page" "$work/parts/page"
mkdir "$work/parts/sketch"
cp "$lab"/sketch/{sketch.css,sound.js,lab-sketch.js} "$lab"/sketch/*.{png,jpg} "$work/parts/sketch/"
cp "$lab"/vintage/* "$work/vintage/vintage/"
python3 - "$work/vintage/vintage" <<'PY'
import pathlib, sys
import oxipng
for picture in pathlib.Path(sys.argv[1]).glob("*.png"):
    oxipng.optimize(picture, level=3)
PY
for part in parts vintage; do
    [ "$(du -sm "$work/$part" | cut -f1)" -lt 48 ] || { echo "$part is too big for jsDelivr"; exit 1; }
done
parts=$(publish "$work/parts" sketch-parts)
vintage=$(publish "$work/vintage" sketch-vintage)
for page in "$lab"/sketch/*.html; do
    sed -i.old -E "s#(open-starter@)[0-9a-f]{40}(/$lab/vintage/)#\1$vintage\2#; s#(open-starter@)[0-9a-f]{40}(/$lab/(page|sketch)/)#\1$parts\2#" "$page"
    rm "$page.old"
done
echo "The sketches now load $parts and $vintage"
