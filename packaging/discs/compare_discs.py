#!/usr/bin/env -S uv run --script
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
# /// script
# requires-python = ">=3.12"
# dependencies = ["oaknut-adfs==16.0.1", "oaknut-afs==16.0.1", "oaknut-dfs==16.0.1"]
# ///
"""Says whether two disc images hold the same disc, as someone using it would see it.

    compare_discs.py EXPECTED_FILEPATH ACTUAL_FILEPATH

This is the standard that a rebuilt disc image must meet to stand for the committed one. Compared:
the size of the disc, its titles and boot option, every directory and file by name, the files'
bytes, load and exec addresses, access, and the dates of an AFS (Level 3 File Server) partition and
of what is in it. An AFS partition's user accounts are compared one by one, and the file that holds
them, $.Passwords, is not compared as bytes: the order of its records means nothing.

Not compared: directory master sequence numbers, the free space map, disc identifiers, where files
lie on the disc and the order in which they were written. They record how an image was made, not
what is on it, and a new release of the tool that makes it may change them.

Exits 0 if the discs are the same, saying so if the images are also byte-identical; otherwise lists
the differences and exits 1.

This is interim, until oaknut-disc has a command that compares images: compare() is then a call to it.
"""
import argparse
import sys
from pathlib import Path

from oaknut.adfs import ADFS
from oaknut.dfs import DFS


def _entries(prefix, root, ignored_bytes=()):
    """What is on one volume, as {what: value}."""
    facts = {}
    for directory, directory_names, filenames in root.walk():
        for name in [*directory_names, *filenames]:
            path = directory / name
            stat, label = path.stat(), f"{prefix}{path}"
            facts[label] = "directory" if stat.is_directory else "file"
            facts[f"{label} access"] = getattr(stat, "afs_access", stat.access).name or "none"
            facts[f"{label} load"] = f"{stat.load_address:08X}"
            facts[f"{label} exec"] = f"{stat.exec_address:08X}"
            if stat.date is not None:
                facts[f"{label} date"] = str(stat.date.date)
            if stat.is_directory:
                if path.supports_title:
                    facts[f"{label} title"] = path.title
            elif str(path) not in ignored_bytes:
                facts[f"{label} bytes"] = path.read_bytes()
    return facts


def describe(filepath):
    """Everything that is compared, as {what: value}."""
    suffix = filepath.suffix.lower()
    facts = {}
    if suffix in (".ssd", ".dsd"):
        for side in range(2 if suffix == ".dsd" else 1):
            prefix = f"::{2 * side}."
            with DFS.from_file(filepath, side=side, read_only=True) as dfs:
                facts[f"{prefix} title"] = dfs.title
                facts[f"{prefix} boot option"] = str(dfs.boot_option)
                facts[f"{prefix} sectors"] = dfs.info["total_sectors"]
                facts |= _entries(prefix, dfs.root)
        return facts
    with ADFS.from_file(filepath, read_only=True) as adfs:
        facts["title"] = adfs.title
        facts["boot option"] = str(adfs.boot_option)
        facts["size"] = adfs.total_size
        facts |= _entries("", adfs.root)
        facts["AFS partition"] = adfs.has_afs_partition
        if adfs.has_afs_partition:
            with adfs.open_afs_partition() as afs:
                info = afs.info_sector
                facts["afs: disc name"] = info.disc_name
                facts["afs: created"] = str(info.date.date)
                facts["afs: cylinders"] = (info.start_cylinder, info.cylinders)
                for user in afs.users.active:
                    label = f"afs: user {user.full_id}"
                    facts[label] = (f"quota {user.free_space}, boot option {user.boot_option}, "
                                    f"system {user.is_system}, locked {user.is_privileges_locked}")
                    facts[f"{label} password"] = user.password.encode("latin-1")  # so never shown
                facts |= _entries("afs:", afs.root, ignored_bytes=["$.Passwords"])
    return facts


def _shown(value):
    return f"{len(value)} bytes" if isinstance(value, bytes) else str(value)


def compare(expected_filepath, actual_filepath):
    """Returns the differences between the two discs, a line for each."""
    expected, actual = describe(expected_filepath), describe(actual_filepath)
    differences = []
    for what in sorted(expected.keys() | actual.keys()):
        if what not in actual:
            differences.append(f"{what}: missing, was {_shown(expected[what])}")
        elif what not in expected:
            differences.append(f"{what}: added, {_shown(actual[what])}")
        elif expected[what] != actual[what]:
            differences.append(f"{what}: was {_shown(expected[what])}, now {_shown(actual[what])}")
    return differences


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("expected_filepath", type=Path)
    parser.add_argument("actual_filepath", type=Path)
    args = parser.parse_args()
    differences = compare(args.expected_filepath, args.actual_filepath)
    if differences:
        print(f"{args.actual_filepath.name}: not the same disc")
        for difference in differences:
            print(f"  {difference}")
        return 1
    identical = args.expected_filepath.read_bytes() == args.actual_filepath.read_bytes()
    print(f"{args.actual_filepath.name}: the same disc" + (", byte for byte" if identical else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
