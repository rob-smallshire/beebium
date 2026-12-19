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
# Say whether two disc images hold the same disc, as someone using it would
# see it: the standard that a rebuilt image must meet to stand for the
# committed one.
#
#   compare-discs.sh EXPECTED_FILEPATH ACTUAL_FILEPATH [GEOMETRY]
#
# GEOMETRY is oaknut-disc's name for the discs' geometry, such as 40t-ds. Give
# it where it is known: oaknut-disc 16.1.0 takes a 40-track double-sided image
# for an 80-track single-sided one, of the same length, and so misses side 2.
#
# oaknut-disc's compare command decides what is on them: names, file contents,
# load and exec addresses, access, dates, titles, boot option and AFS accounts
# count, and directory sequence numbers, the free space map and where files
# lie do not. It does not look at the size of a disc, so that an empty
# 40-track disc is the same to it as an empty 80-track one. The images must
# therefore also be of the same length, and have the same size, geometry and
# partitions by oaknut-disc's stat command.
#
# Exits 0 if the discs are the same, saying so if the images are also
# byte-identical; 1 if they differ, listing the differences; and with
# oaknut-disc's own code if it cannot compare them.
#
set -euo pipefail

expected_filepath="$1"
actual_filepath="$2"
geometry="${3:-}"
name="$(basename "$actual_filepath")"

expected_size="$(wc -c < "$expected_filepath" | tr -d ' ')"
actual_size="$(wc -c < "$actual_filepath" | tr -d ' ')"
if [ "$expected_size" -ne "$actual_size" ]; then
    echo "$name: not the same disc: $actual_size bytes long, not $expected_size"
    exit 1
fi

oakdisc() { uvx --python 3.13 --from "oaknut-disc==16.1.0" oaknut-disc "$@"; }

# stat ignores a geometry that comes without a filesystem.
case "$actual_filepath" in
    *.ssd | *.dsd) filesystem=acorn-dfs ;;
    *) filesystem=adfs ;;
esac

# The rows of the stat report that say how big a disc and its partitions are.
# The free space is not one: it can depend on how the image was made.
shape() {
    oakdisc stat --as tsv ${geometry:+--filesystem "$filesystem" --geometry "$geometry"} "$1" |
        sed 's/^# //' | grep -E '^(Size|Geometry|Range)'
}

status=0
oakdisc compare --as tsv \
    ${geometry:+--left-filesystem "$filesystem" --left-geometry "$geometry"} \
    ${geometry:+--right-filesystem "$filesystem" --right-geometry "$geometry"} \
    "$expected_filepath" "$actual_filepath" || status=$?
if [ "$status" -eq 0 ]; then
    expected_shape="$(shape "$expected_filepath")"
    actual_shape="$(shape "$actual_filepath")"
    diff <(echo "$expected_shape") <(echo "$actual_shape") || status=1
fi
case "$status" in
    0) if cmp -s "$expected_filepath" "$actual_filepath"; then
           echo "$name: the same disc, byte for byte"
       else
           echo "$name: the same disc"
       fi ;;
    1) echo "$name: not the same disc" ;;
    *) echo "$name: cannot be compared" >&2 ;;
esac
exit "$status"
