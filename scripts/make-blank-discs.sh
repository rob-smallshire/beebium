#!/usr/bin/env bash
#
# Rebuild the blank floppy templates in discs/blank/, one empty disc per
# format, which the server lists (list-blank-discs, DiscService.ListBlankDiscs)
# and copies into place (create-disc, DiscService.CreateDisc). A template's
# file name is its label plus the extension the server's format detection
# needs, so adding a format is adding a line below.
#
#   make-blank-discs.sh [OUT_DIRPATH]   build (default: the committed discs/blank/)
#   make-blank-discs.sh --check         build into a temporary directory; fail
#                                       unless every image is the same disc as
#                                       the committed one and the set matches
#
# What "the same disc" means is in packaging/discs/compare-discs.sh. oaknut is
# pinned to an exact version, which fixes all its packages, and an empty DFS
# or ADFS disc carries no date.
#
set -euo pipefail

HERE_DIRPATH="$(cd "$(dirname "$0")" && pwd)"
COMMITTED_DIRPATH="$HERE_DIRPATH/../discs/blank"
COMPARE_FILEPATH="$HERE_DIRPATH/../packaging/discs/compare-discs.sh"

OAKNUT=(uvx --python 3.13 --from "oaknut-disc==16.1.0" oaknut-disc)

# Each template: its file name, then the geometry oaknut creates it with.
TEMPLATES=(
    "Acorn DFS 40T SS 100K.ssd|40t-ss"
    "Acorn DFS 80T SS 200K.ssd|80t-ss"
    "Acorn DFS 40T DS 200K.dsd|40t-ds"
    "Acorn DFS 80T DS 400K.dsd|80t-ds"
    "Acorn ADFS S 160K.ads|s"
    "Acorn ADFS M 320K.adm|m"
    "Acorn ADFS L 640K.adl|l"
)

build() {
    local out_dirpath="$1"
    mkdir -p "$out_dirpath"
    local template filename geometry
    for template in "${TEMPLATES[@]}"; do
        filename="${template%%|*}"
        geometry="${template##*|}"
        rm -f "$out_dirpath/$filename"
        "${OAKNUT[@]}" create --geometry "$geometry" "$out_dirpath/$filename"
    done
}

if [[ "${1:-}" == "--check" ]]; then
    work_dirpath="$(mktemp -d)"
    trap 'rm -rf "$work_dirpath"' EXIT
    build "$work_dirpath"
    status=0
    if ! diff <(ls "$work_dirpath") <(ls "$COMMITTED_DIRPATH"); then
        status=1
    fi
    for template in "${TEMPLATES[@]}"; do
        filename="${template%%|*}"
        "$COMPARE_FILEPATH" "$COMMITTED_DIRPATH/$filename" "$work_dirpath/$filename" "${template##*|}" || status=1
    done
    if [[ $status -eq 0 ]]; then
        echo "blank discs reproduce the committed set"
    else
        echo "blank discs differ from the committed set" >&2
    fi
    exit $status
fi

build "${1:-$COMMITTED_DIRPATH}"
