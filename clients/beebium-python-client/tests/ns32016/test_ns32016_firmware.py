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

"""The packaged firmware: the three Pandora images ship in the plugin, each exactly 32 KB and with
the SHA-256 Rob approved for shipping, and the manifest declares all three with V2.00 the default.
Needs no server, so it runs wherever the checkout is present.
"""
import json

import pytest

import ns32016_host as host


def test_three_pandora_images_ship():
    """Rob's per-item yes of 18 December 2026: all three 32 KB images, no other copyrighted file."""
    shipped = sorted(p.name for p in host.ROMS_FOLDER.glob("*.rom"))
    assert shipped == sorted(host.BUNDLED_PANDORA)


@pytest.mark.parametrize("filename, expected_sha256", sorted(host.BUNDLED_PANDORA.items()))
def test_bundled_image_hash_and_size(filename, expected_sha256):
    """Each shipped image is exactly 32 KB (two 27128 EPROMs) and byte-for-byte the approved one."""
    path = host.ROMS_FOLDER / filename
    assert path.is_file(), f"missing bundled ROM {filename}"
    assert path.stat().st_size == 32768, f"{filename} is not 32 KB"
    assert host.sha256(path) == expected_sha256, f"{filename} is not the approved image"


def test_manifest_declares_all_three_with_v2_default():
    """The manifest lists the three ROMs (32 KB each) and the rom parameter defaults to V2.00."""
    manifest = json.loads(host.MANIFEST.read_text())
    assert manifest["cli"] == "tube-32016"
    roms = {entry["filename"]: entry for entry in manifest["roms"]}
    assert set(roms) == set(host.BUNDLED_PANDORA)
    for entry in roms.values():
        assert entry["size"] == 32768
    rom_parameter = next(p for p in manifest["parameters"] if p["key"] == "rom")
    assert rom_parameter["default"] == host.DEFAULT_PANDORA
    assert rom_parameter["bundled"] == "rom"
