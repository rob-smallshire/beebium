#!/usr/bin/env bash
# Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
#
# This file is part of Beebium.
#
# Beebium is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. Beebium is distributed in the hope that it will
# be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
# You should have received a copy of the GNU General Public License along with Beebium.
# If not, see <https://www.gnu.org/licenses/>.
#
# Build the blank hard disc templates: an empty ADFS hard disc of each size,
# which the server lists (list-blank-hard-discs, DiscService.ListBlankHardDiscs)
# and inflates for a user (create-hard-disc, DiscService.CreateHardDisc). Each
# is a pair sharing a base name, the label: "<label>.dat.gz", the image
# compressed with gzip (an empty disc is nearly all zeros), and "<label>.dsc",
# its 22-byte geometry.
#
#   make-blank-hard-discs.sh [OUT_DIRPATH]   build (default: the committed
#                                            discs/blank-hard-discs/)
#   make-blank-hard-discs.sh --check         build into a temporary directory;
#                                            fail unless each disc is the same
#                                            disc as the committed one and the
#                                            set matches
#
# gzip -n leaves out the name and time, so a rebuild on one host gives the same
# bytes. Another gzip may compress differently, so --check compares the discs,
# not the archives: it inflates both and asks packaging/discs/compare-discs.sh,
# and requires the .dsc files to be byte-identical. oaknut is pinned to the
# version the floppy templates use; an empty ADFS disc carries no date.
#
set -euo pipefail

HERE_DIRPATH="$(cd "$(dirname "$0")" && pwd)"
COMMITTED_DIRPATH="$HERE_DIRPATH/../discs/blank-hard-discs"
COMPARE_FILEPATH="$HERE_DIRPATH/../packaging/discs/compare-discs.sh"

OAKNUT=(uvx --python 3.13 --from "oaknut-disc==16.1.1" oaknut-disc)

# Each template: its label, then the geometry oaknut creates it with.
TEMPLATES=(
    "Acorn ADFS 10 MB|capacity=10MB"
    "Acorn ADFS 20 MB|capacity=20MB"
    "Acorn ADFS 30 MB|capacity=30MB"
)

build() {
    local out_dirpath="$1"
    mkdir -p "$out_dirpath"
    local scratch_dirpath
    scratch_dirpath="$(mktemp -d)"
    local template label geometry
    for template in "${TEMPLATES[@]}"; do
        label="${template%%|*}"
        geometry="${template##*|}"
        "${OAKNUT[@]}" create --geometry "$geometry" --sidecar dsc "$scratch_dirpath/$label.dat"
        gzip -n -9 -c "$scratch_dirpath/$label.dat" > "$out_dirpath/$label.dat.gz"
        cp "$scratch_dirpath/$label.dsc" "$out_dirpath/$label.dsc"
    done
    rm -r "$scratch_dirpath"
}

if [[ "${1:-}" == "--check" ]]; then
    work_dirpath="$(mktemp -d)"
    trap 'rm -rf "$work_dirpath"' EXIT
    build "$work_dirpath/built"
    status=0
    if ! diff <(ls "$work_dirpath/built") <(ls "$COMMITTED_DIRPATH"); then
        status=1
    fi
    mkdir -p "$work_dirpath/committed" "$work_dirpath/rebuilt"
    for template in "${TEMPLATES[@]}"; do
        label="${template%%|*}"
        # compare-discs.sh finds the geometry in the .dsc beside each image.
        gzip -d -c "$COMMITTED_DIRPATH/$label.dat.gz" > "$work_dirpath/committed/$label.dat"
        cp "$COMMITTED_DIRPATH/$label.dsc" "$work_dirpath/committed/$label.dsc"
        gzip -d -c "$work_dirpath/built/$label.dat.gz" > "$work_dirpath/rebuilt/$label.dat"
        cp "$work_dirpath/built/$label.dsc" "$work_dirpath/rebuilt/$label.dsc"
        if ! cmp -s "$COMMITTED_DIRPATH/$label.dsc" "$work_dirpath/built/$label.dsc"; then
            echo "$label.dsc: not the same geometry"
            status=1
        fi
        "$COMPARE_FILEPATH" "$work_dirpath/committed/$label.dat" \
            "$work_dirpath/rebuilt/$label.dat" || status=1
    done
    if [[ $status -eq 0 ]]; then
        echo "blank hard discs reproduce the committed set"
    else
        echo "blank hard discs differ from the committed set" >&2
    fi
    exit $status
fi

build "${1:-$COMMITTED_DIRPATH}"
