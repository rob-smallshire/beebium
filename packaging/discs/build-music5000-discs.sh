#!/usr/bin/env bash
#
# Build the bundled Music 5000 discs and ROMs from Colin Fraser's original
# images, producing the committed artifacts: the disc tarballs the CMake build
# decompresses into the library and the model-b-plus-128k-music-5000 preset
# (see DiscPaths / deployment.md), the preset's own library of Amplinex
# issues, and the two ROMs, which live in roms/ with every other ROM:
#
#   discs/library/hybrid-music-5000-system-4.tar.xz
#       hybrid-music-5000-system-4.ssd   the Music 5000 System Disk, adapted
#   discs/preset-libraries/model-b-plus-128k-music-5000/<id>.tar.xz
#       amplinex_<issue>.ssd             one issue of a double-issue image,
#                                        copied file by file into its own
#                                        single-sided image (001-004, 007,
#                                        008, 010, 012, 014, 015)
#       amplinex_<issue>.dsd             a single-issue image, unchanged
#                                        (005, 006, 009, 011, 013, 016)
#       amplinex-music_001-005.dsd       the music compilation, unchanged
#   roms/hybrid-ample_1_00.rom           the AMPLE Nucleus 1.00 ROM, from the
#                                        system disc
#   roms/hybrid-anhf.rom                 the AMPLE Nucleus Help File ROM, from
#                                        it, padded to 16 KiB
#
# Each Amplinex tarball sits beside its curated sidecar, whose sha1 is that of
# the image the build makes; the sidecars are not written here.
#
#   build-music5000-discs.sh [OUT_DIRPATH]   build (default: the committed
#                                            directories above; with
#                                            OUT_DIRPATH, the tarballs and
#                                            ROMs all go there)
#   build-music5000-discs.sh --check         build twice; fail unless both
#                                            builds are byte-identical and
#                                            match the committed tarballs
#                                            and ROMs
#
# The parts are the originals, committed verbatim under music5000-parts/ with
# their provenance (PROVENANCE.md). The system disc is adapted with two
# changes, both made by oaknut-disc so they are reproducible from the original:
#
#   1. $.!BOOT is replaced by a copy of $.runner, AMPLE Studio's own start-up
#      script, without its "M4" INSTALL line. Colin Fraser's page says that
#      with real ROMs fitted the !BOOT can be replaced by runner, and that
#      without a Music 4000 runner can be edited so the M2/M4 modules do not
#      install; the M4 (Music 4000 keyboard) module polls the user port and
#      hangs without the keyboard.
#   2. The boot option is set to 3 (*EXEC), so Shift-Break runs it (the
#      original is 0, so Shift-Break does nothing).
#
# A double-issue Amplinex image carries one issue per side. Each side becomes
# a fresh SSD created with that side's own DFS title, into which every
# directory the side's listing shows is copied (side 0 is source.dsd:D.*,
# side 2 source.dsd::2.D.*); copying $.* alone would take only the root
# directory's files. The copies lay the files out afresh, so only the sector
# layout differs from the source side.
#
# The ROM images are extracted from the disc. The AMPLE ROM is unchanged. The
# Help File ROM was saved as &3FFF bytes, one short of its 16 KiB EPROM, so
# it is padded with one &FF, an erased EPROM byte.
#
# DETERMINISM: oaknut is pinned to exact versions, the ROM images are copied
# byte for byte, and each tarball is written with numeric owner 0, empty user
# and group names, mode 0644 and a fixed mtime (1986-01-01, the Music 5000's
# year), so it records nothing about the builder. Verify with --check.
#
set -euo pipefail

HERE_DIRPATH="$(cd "$(dirname "$0")" && pwd)"
PARTS_DIRPATH="$HERE_DIRPATH/music5000-parts"
COMMITTED_DIRPATH="$HERE_DIRPATH/../../discs/library"
COMMITTED_ROM_DIRPATH="$HERE_DIRPATH/../../roms"
COMMITTED_PRESET_LIBRARY_DIRPATH="$HERE_DIRPATH/../../discs/preset-libraries/model-b-plus-128k-music-5000"
SYSTEM_ID="hybrid-music-5000-system-4"
# Each double-issue image, with the issue on side 0 and the one on side 2.
SPLIT_ISSUES=(
    "anex0102 001 002"
    "anex0304 003 004"
    "anex0708 007 008"
    "anex1012 010 012"
    "anex1415 014 015"
)
# Each single-issue image, with its issue.
WHOLE_ISSUES=(
    "anex05 005"
    "anex06 006"
    "anex09 009"
    "anex11 011"
    "anex13 013"
    "anex16 016"
)
MUSIC_PART="anex1-5m"
MUSIC_ID="amplinex-music_001-005"
AMPLE_ROM_FILENAME="hybrid-ample_1_00.rom"
ANHF_ROM_FILENAME="hybrid-anhf.rom"
EPOCH_SECONDS=504921600   # 1986-01-01T00:00:00Z

# 13.6.1 is the first release addressing a .dsd's second side as ::2.
OAKNUT_VERSION="13.6.1"
OAKNUT=(uvx --python 3.13
    --from "oaknut-disc==$OAKNUT_VERSION"
    --with "oaknut-adfs==$OAKNUT_VERSION"
    --with "oaknut-afs==$OAKNUT_VERSION"
    --with "oaknut-basic==$OAKNUT_VERSION"
    --with "oaknut-cli==$OAKNUT_VERSION"
    --with "oaknut-codecs==$OAKNUT_VERSION"
    --with "oaknut-dfs==$OAKNUT_VERSION"
    --with "oaknut-discimage==$OAKNUT_VERSION"
    --with "oaknut-exception==$OAKNUT_VERSION"
    --with "oaknut-extension==$OAKNUT_VERSION"
    --with "oaknut-file==$OAKNUT_VERSION"
    --with "oaknut-filesystem==$OAKNUT_VERSION"
    oaknut-disc)

# Every Amplinex item id, in issue order.
amplinex_ids() {
    local entry part first second issue
    for entry in "${SPLIT_ISSUES[@]}"; do
        read -r part first second <<< "$entry"
        echo "amplinex_$first"
        echo "amplinex_$second"
    done
    for entry in "${WHOLE_ISSUES[@]}"; do
        read -r part issue <<< "$entry"
        echo "amplinex_$issue"
    done
    echo "$MUSIC_ID"
}

# Copy one side of SOURCE_FILEPATH (SIDE_SPEC "" for side 0, "::2" for side
# 2) into a fresh single-sided OUT_FILEPATH titled as that side.
split_side() {
    local source_filepath="$1" side_spec="$2" out_filepath="$3"
    local title directory_name
    title="$("${OAKNUT[@]}" title "$source_filepath$side_spec")"
    "${OAKNUT[@]}" create "$out_filepath" --title "$title"
    local separator=":"
    [ -n "$side_spec" ] && separator="$side_spec."
    while IFS=$'\t' read -r directory_name type _; do
        [ "$type" = "dir" ] || continue
        "${OAKNUT[@]}" cp "$source_filepath$separator$directory_name.*" "$out_filepath:$directory_name/"
    done < <("${OAKNUT[@]}" ls "$source_filepath$side_spec")
}

# Make every Amplinex image in WORK_DIRPATH, and its tarball in OUT_DIRPATH.
build_amplinex() {
    local work_dirpath="$1" out_dirpath="$2"
    local entry part first second issue
    for entry in "${SPLIT_ISSUES[@]}"; do
        read -r part first second <<< "$entry"
        split_side "$PARTS_DIRPATH/$part.dsd" "" "$work_dirpath/amplinex_$first.ssd"
        split_side "$PARTS_DIRPATH/$part.dsd" "::2" "$work_dirpath/amplinex_$second.ssd"
        write_tarball "$work_dirpath" "$out_dirpath/amplinex_$first.tar.xz" "amplinex_$first.ssd"
        write_tarball "$work_dirpath" "$out_dirpath/amplinex_$second.tar.xz" "amplinex_$second.ssd"
    done
    for entry in "${WHOLE_ISSUES[@]}"; do
        read -r part issue <<< "$entry"
        cp "$PARTS_DIRPATH/$part.dsd" "$work_dirpath/amplinex_$issue.dsd"
        write_tarball "$work_dirpath" "$out_dirpath/amplinex_$issue.tar.xz" "amplinex_$issue.dsd"
    done
    cp "$PARTS_DIRPATH/$MUSIC_PART.dsd" "$work_dirpath/$MUSIC_ID.dsd"
    write_tarball "$work_dirpath" "$out_dirpath/$MUSIC_ID.tar.xz" "$MUSIC_ID.dsd"
    echo "wrote $(amplinex_ids | wc -l | tr -d ' ') Amplinex tarballs in $out_dirpath"
}

# Write the named files from WORK_DIRPATH into OUT_FILEPATH, recording nothing
# about the builder.
write_tarball() {
    local work_dirpath="$1" out_filepath="$2"
    shift 2
    python3 -I -c '
import lzma, sys, tarfile
work_dirpath, out_filepath, epoch_seconds, *names = sys.argv[1:]
with lzma.open(out_filepath, "wb", preset=6) as xz:
    with tarfile.open(fileobj=xz, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for name in names:
            info = tar.gettarinfo(f"{work_dirpath}/{name}", arcname=name)
            info.uid = info.gid = 0
            info.uname = info.gname = ""
            info.mode = 0o644
            info.mtime = int(epoch_seconds)
            with open(f"{work_dirpath}/{name}", "rb") as f:
                tar.addfile(info, f)
' "$work_dirpath" "$out_filepath" "$EPOCH_SECONDS" "$@"
}

build() {
    local out_dirpath="$1" rom_out_dirpath="$2" library_out_dirpath="$3"
    local work_dirpath
    work_dirpath="$(mktemp -d)"
    # shellcheck disable=SC2064  # expand now, for this call's directory
    trap "rm -rf '$work_dirpath'" RETURN
    local ssd_filepath="$work_dirpath/$SYSTEM_ID.ssd"

    cp "$PARTS_DIRPATH/M5000-4.ssd" "$ssd_filepath"

    # The ROM images, byte for byte from the original disc.
    "${OAKNUT[@]}" get "$ssd_filepath:R.AMPLE" "$work_dirpath/$AMPLE_ROM_FILENAME" --meta-format none
    "${OAKNUT[@]}" get "$ssd_filepath:\$.ANHF" "$work_dirpath/$ANHF_ROM_FILENAME" --meta-format none
    python3 -I -c '
import sys
data = open(sys.argv[1], "rb").read()
assert len(data) == 16383, f"ANHF is {len(data)} bytes, expected 16383"
open(sys.argv[1], "wb").write(data + b"\xff")
' "$work_dirpath/$ANHF_ROM_FILENAME"

    # !BOOT := runner without the Music 4000 module, run by *EXEC.
    "${OAKNUT[@]}" cat "$ssd_filepath:\$.runner" > "$work_dirpath/runner"
    python3 -I -c '
import sys
data = open(sys.argv[1], "rb").read()
line = b"\"M4\" INSTALL\r"
assert data.count(line) == 1, "runner has no single M4 INSTALL line"
open(sys.argv[2], "wb").write(data.replace(line, b""))
' "$work_dirpath/runner" "$work_dirpath/boot"
    "${OAKNUT[@]}" rm "$ssd_filepath:\$.!BOOT"
    "${OAKNUT[@]}" put "$ssd_filepath:\$.!BOOT" "$work_dirpath/boot" \
        --load 0x00000000 --exec 0x0003FFFF --meta-format none
    "${OAKNUT[@]}" opt "$ssd_filepath" EXEC

    mkdir -p "$out_dirpath" "$rom_out_dirpath" "$library_out_dirpath"
    write_tarball "$work_dirpath" "$out_dirpath/$SYSTEM_ID.tar.xz" "$SYSTEM_ID.ssd"
    cp "$work_dirpath/$AMPLE_ROM_FILENAME" "$work_dirpath/$ANHF_ROM_FILENAME" "$rom_out_dirpath/"
    echo "wrote $out_dirpath/$SYSTEM_ID.tar.xz"
    build_amplinex "$work_dirpath" "$library_out_dirpath"
    echo "wrote $rom_out_dirpath/$AMPLE_ROM_FILENAME and $rom_out_dirpath/$ANHF_ROM_FILENAME"
}

check() {
    local check_dirpath
    check_dirpath="$(mktemp -d)"
    # shellcheck disable=SC2064
    trap "rm -rf '$check_dirpath'" EXIT
    build "$check_dirpath/first" "$check_dirpath/first" "$check_dirpath/first"
    build "$check_dirpath/second" "$check_dirpath/second" "$check_dirpath/second"
    local id rom_filename
    cmp "$check_dirpath/first/$SYSTEM_ID.tar.xz" "$check_dirpath/second/$SYSTEM_ID.tar.xz"
    cmp "$check_dirpath/first/$SYSTEM_ID.tar.xz" "$COMMITTED_DIRPATH/$SYSTEM_ID.tar.xz"
    for id in $(amplinex_ids); do
        cmp "$check_dirpath/first/$id.tar.xz" "$check_dirpath/second/$id.tar.xz"
        cmp "$check_dirpath/first/$id.tar.xz" "$COMMITTED_PRESET_LIBRARY_DIRPATH/$id.tar.xz"
    done
    # Each image is the one its curated sidecar describes.
    python3 -I -c '
import hashlib, json, lzma, sys, tarfile
check_dirpath, sidecar_dirpath, *ids = sys.argv[1:]
for item_id in ids:
    sidecar = json.load(open(f"{sidecar_dirpath}/{item_id}.json"))
    with tarfile.open(f"{check_dirpath}/{item_id}.tar.xz") as tar:
        data = tar.extractfile(sidecar["filename"]).read()
    actual, expected = hashlib.sha1(data).hexdigest(), sidecar["sha1"]
    if actual != expected:
        sys.exit(f"{item_id}: the image has SHA-1 {actual}, its sidecar says {expected}")
' "$check_dirpath/first" "$COMMITTED_PRESET_LIBRARY_DIRPATH" $(amplinex_ids)
    for rom_filename in "$AMPLE_ROM_FILENAME" "$ANHF_ROM_FILENAME"; do
        cmp "$check_dirpath/first/$rom_filename" "$check_dirpath/second/$rom_filename"
        cmp "$check_dirpath/first/$rom_filename" "$COMMITTED_ROM_DIRPATH/$rom_filename"
    done
    echo "reproducible: two builds are byte-identical, match the committed tarballs and ROMs, and each Amplinex image has its sidecar's SHA-1"
}

if [ "${1:-}" = "--check" ]; then
    check
else
    build "${1:-$COMMITTED_DIRPATH}" "${1:-$COMMITTED_ROM_DIRPATH}" "${1:-$COMMITTED_PRESET_LIBRARY_DIRPATH}"
fi
