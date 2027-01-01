# Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

"""A machine's non-volatile configuration from a preset and the command line
(#332, #308): what start, capture-screenshot, resolve-preset, create-preset and
a saved machine make of it. The vocabulary's encodings are tested in C++
(tests/test_nvram_vocabulary.cpp).
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.exceptions import ServerNotFoundError
from beebium.client.installation import ServerInstallation

VARIANT = "master-128"
BOOT_TEXT = "BOOTED FROM DISC"
# The prompt the machine is left at when its disc was not booted.
NOT_BOOTED = "BASIC"
DFS_BANK = 9

SECTOR_SIZE = 256
DFS_SECTORS = 800


def _boot_disc(filepath: Path) -> Path:
    """A DFS disc whose only file is a !BOOT that prints BOOT_TEXT, with
    *OPT 4,3: a boot *EXECs it."""
    boot = f'PRINT "{BOOT_TEXT}"\r'.encode("ascii")
    names = bytearray(SECTOR_SIZE)
    names[0:8] = b"BOOTDISC"
    names[8:16] = b"!BOOT  $"
    details = bytearray(SECTOR_SIZE)
    details[5] = 8  # one file
    details[6] = (3 << 4) | (DFS_SECTORS >> 8)
    details[7] = DFS_SECTORS & 0xFF
    details[12:14] = len(boot).to_bytes(2, "little")
    details[15] = 2  # its first sector
    image = bytes(names + details) + boot
    filepath.write_bytes(image.ljust(DFS_SECTORS * SECTOR_SIZE, b"\0"))
    return filepath


@pytest.fixture
def installation(beebium_server_filepath: Path | None) -> ServerInstallation:
    try:
        installation = (ServerInstallation.default() if beebium_server_filepath is None
                        else ServerInstallation.coerce(beebium_server_filepath))
        installation.command(VARIANT)
        return installation
    except ServerNotFoundError as e:
        pytest.skip(str(e))


@pytest.fixture
def run(installation: ServerInstallation):
    """Run a subcommand, of the Master unless another variant is named."""
    def _run(*arguments: str, variant: str = VARIANT) -> subprocess.CompletedProcess[str]:
        return subprocess.run([*installation.command(variant), *map(str, arguments)],
                              capture_output=True, text=True, timeout=60)
    return _run


@pytest.fixture
def boot_disc(tmp_path: Path) -> Path:
    return _boot_disc(tmp_path / "boot.ssd")


def _preset(tmp_path: Path, **keys: object) -> Path:
    filepath = tmp_path / "configured.preset.beebium"
    filepath.write_text(json.dumps({"name": "Configured", "model": VARIANT, **keys}))
    return filepath


def _screen(bbc: Beebium) -> str:
    return bbc.video.screen_text().text


def _at_prompt_with(bbc: Beebium, text: str) -> bool:
    lines = [line.rstrip() for line in _screen(bbc).splitlines() if line.strip()]
    return bool(lines) and lines[-1] == ">" and text in _screen(bbc)


def _settles_showing(bbc: Beebium, text: str) -> bool:
    bbc.system.set_speed_multiplier(0.0)
    return bbc.run_until_or_timeout(lambda: _at_prompt_with(bbc, text), 15.0)


@pytest.mark.parametrize("arguments", [
    ["--auto-boot", "--configure", f"FILE {DFS_BANK}"],
    ["--configure", f"Boot, file {DFS_BANK}"],
    # BOOT is byte 16 bit 4, over the words' NOBOOT; FILE 9, LANG 12 byte 5.
    ["--configure", "NOBOOT", "--nvram-byte", "16=&92", "--nvram-byte", "5=0xC9"],
])
def test_the_command_line_boots_the_disc(launch_bbc, boot_disc: Path,
                                         arguments: list[str]) -> None:
    bbc = launch_bbc(variant=VARIANT, extra_args=["--floppy", f"0:{boot_disc}", *arguments])
    assert _settles_showing(bbc, BOOT_TEXT), _screen(bbc)


def test_auto_boot_on_an_integra_b_is_its_ibos_boot(launch_bbc, boot_disc: Path) -> None:
    """IBOS reads its own configuration, not the keyboard link."""
    bbc = launch_bbc(variant="model-b-integra-b", extra_args=[
        "--fdc", "acorn-1770", "--sideways", "slot=1:type=rom:image=acorn-dfs_2_26.rom",
        "--floppy", f"0:{boot_disc}", "--auto-boot"])
    assert _settles_showing(bbc, BOOT_TEXT), _screen(bbc)


def test_a_resolved_integra_b_with_a_coprocessor_is_configured_for_the_tube(
        run, tmp_path: Path) -> None:
    def tube(**keys: object) -> bool:
        preset = tmp_path / "ib.preset.beebium"
        preset.write_text(json.dumps({"name": "IB", "model": "model-b-integra-b", **keys}))
        resolved = run("resolve-preset", preset, variant="model-b-integra-b")
        assert resolved.returncode == 0, resolved.stderr
        return json.loads(resolved.stdout)["nvram"]["configure"]["tube"]

    assert tube() is False
    assert tube(extensions=[{"name": "acorn-65c02-coprocessor"}]) is True


def test_a_preset_boots_its_disc_and_the_command_line_overrides_it(
        launch_bbc, tmp_path: Path, boot_disc: Path) -> None:
    preset = _preset(
        tmp_path, nvram={"configure": {"boot": True, "file": DFS_BANK}},
        storage={"floppy_drives": [{"drive": 0, "image_uri": str(boot_disc)}]})
    bbc = launch_bbc(preset=str(preset), variant=VARIANT)
    assert _settles_showing(bbc, BOOT_TEXT), _screen(bbc)

    unbooted = launch_bbc(preset=str(preset), variant=VARIANT,
                          extra_args=["--configure", "NOBOOT"])
    assert _settles_showing(unbooted, NOT_BOOTED), _screen(unbooted)
    assert BOOT_TEXT not in _screen(unbooted)


def test_capture_screenshot_applies_the_configuration(run, tmp_path: Path) -> None:
    """MODE 0's picture is not MODE 7's, so the configured mode was used."""
    def capture(name: str, *arguments: str) -> bytes:
        output = tmp_path / name
        result = run("capture-screenshot", "--output", output, "--duration", "2", *arguments)
        assert result.returncode == 0, result.stderr
        return output.read_bytes()

    seed = capture("seed.png")
    assert capture("again.png") == seed
    assert capture("mode0.png", "--screen-mode", "0") != seed


@pytest.mark.parametrize("arguments, sentence", [
    (["--configure", "BOOTS"], "'BOOTS' is not a *CONFIGURE option"),
    (["--configure", "MODE 9"], "MODE needs a number from 0 to 7 or from 128 to 135."),
    (["--screen-mode", "9"], "--screen-mode must be a number from 0 to 7 or from 128 to 135"),
    (["--nvram-byte", "50=1"], "beyond this model's non-volatile store"),
    (["--nvram-byte", "16"], "is not <address>=<value>"),
])
def test_a_bad_option_stops_the_launch_with_a_sentence(run, arguments: list[str],
                                                       sentence: str) -> None:
    result = run("start", *arguments)
    assert result.returncode != 0
    assert sentence in result.stderr


@pytest.mark.parametrize("nvram, path, sentence", [
    ({"configure": {"boots": True}}, "/nvram/configure/boots", "'boots' is not one of"),
    ({"configure": {"drive": "tape"}}, "/nvram/configure/drive", '"hard" or "floppy"'),
    ({"bytes": {"50": 1}}, "/nvram/bytes/50", "beyond this model's non-volatile store"),
    ({"bytes": {"46": 256}}, "/nvram/bytes/46", "from 0 to 255"),
])
def test_a_bad_preset_stops_the_launch_and_is_located(run, tmp_path: Path, nvram: dict,
                                                      path: str, sentence: str) -> None:
    preset = _preset(tmp_path, nvram=nvram)
    started = run("start", "--preset", preset)
    assert started.returncode != 0
    assert sentence in started.stderr

    resolved = json.loads(run("resolve-preset", preset, "--json").stdout)
    errors = [d for d in resolved["diagnostics"] if d["severity"] == "error"]
    assert [error["path"] for error in errors] == [path]
    assert errors[0]["location"] == "Configuration"


def test_a_model_b_has_no_configuration(run, tmp_path: Path) -> None:
    sentence = "This model keeps no non-volatile configuration."
    for arguments in (["--configure", "BOOT"], ["--nvram-byte", "1=1"]):
        result = run("start", *arguments, variant="model-b")
        assert result.returncode != 0
        assert sentence in result.stderr
    preset = tmp_path / "b.preset.beebium"
    preset.write_text(json.dumps({"name": "B", "model": "model-b", "nvram": {}}))
    result = run("start", "--preset", preset, variant="model-b")
    assert result.returncode != 0
    assert sentence in result.stderr


def test_create_preset_writes_what_resolve_preset_fills_in(run, tmp_path: Path) -> None:
    output = tmp_path / "made.beebium-preset"
    created = run("create-preset", "--name", "Made", "--output", output, "--auto-boot",
                  "--screen-mode", "135", "--configure", "HARD", "--nvram-byte", "46=&FF")
    assert created.returncode == 0, created.stderr
    document = json.loads(run("show-preset", output).stdout)
    assert document["nvram"] == {"configure": {"mode": 135, "drive": "hard", "boot": True},
                                 "bytes": {"46": 255}}

    resolved = json.loads(run("resolve-preset", output).stdout)["nvram"]
    assert resolved["bytes"] == {"46": 255}
    assert resolved["configure"] == {
        "file": 13, "lang": 12, "unplug": [], "mode": 135, "tv": [0, 1], "fdrive": 3,
        "caps": "lock", "dir": False, "drive": "hard", "delay": 50, "repeat": 10, "ignore": 10,
        "tube": True, "baud": 4, "print": 1, "loud": True, "tube_location": "internal",
        "scroll": True, "boot": True, "data": 4}


def test_the_schema_describes_every_option(run) -> None:
    schema = json.loads(run("describe-preset-schema").stdout)
    [section] = [s for s in schema["sections"] if s["type"] == "nvram"]
    assert section["size"] == 50
    assert section["vocabulary"] == "acorn-mos-3"
    options = {option["key"]: option for option in section["options"]}
    assert options["boot"] | {"description": ""} == {
        "key": "boot", "label": "Auto-boot", "kind": "flag",
        "choices": [{"value": True, "configure": "BOOT"},
                    {"value": False, "configure": "NOBOOT"}],
        "configure": ["BOOT", "NOBOOT"], "default": False,
        "occupies": [{"byte": 16, "bits": [4]}], "description": ""}
    assert options["mode"]["ranges"] == [{"min": 0, "max": 7}, {"min": 128, "max": 135}]
    assert options["station"]["preset_key"] == "econet.station"
    assert all(option["description"].endswith(".") for option in section["options"])

    model_b = json.loads(run("describe-preset-schema", variant="model-b").stdout)
    assert "nvram" not in [s["type"] for s in model_b["sections"]]


def _kept_configuration(machine: Path) -> bytes:
    """The 50 bytes of CMOS RAM in a saved machine's clock: registers 14 to 63
    of the 64 that end its file, before the 8-byte time offset."""
    contents = (machine / "nvram" / "master-128-cmos.bin").read_bytes()[-72:]
    return contents[14:64]


def test_a_saved_machine_keeps_its_own_until_its_battery_is_reset(
        run, installation: ServerInstallation, tmp_path: Path) -> None:
    machine = tmp_path / "Master.beebium-machine"
    created = run("create-machine", "--preset",
                  _preset(tmp_path, nvram={"configure": {"delay": 40}}),
                  "--nvram-byte", "46=1", "--output", machine)
    assert created.returncode == 0, created.stderr

    def bytes_with(*arguments: str) -> tuple[int, int]:
        with Beebium.launch(server=installation, variant=VARIANT,
                            extra_args=["--machine", str(machine), *arguments]):
            pass
        store = _kept_configuration(machine)
        return store[12], store[46]

    assert bytes_with("--configure", "DELAY 60") == (60, 1)
    # Kept at that shutdown, over the preset and a new command line.
    assert bytes_with("--configure", "DELAY 70") == (60, 1)

    # A preset made from the machine has what it keeps, and nothing else of its.
    output = tmp_path / "copy.beebium-preset"
    copied = run("create-preset", "--from", machine, "--name", "Copy", "--output", output,
                 "--unpack")
    assert copied.returncode == 0, copied.stderr
    assert json.loads((output / "preset.json").read_text())["nvram"] == {
        "configure": {"delay": 60}, "bytes": {"46": 1}}
    assert [path.name for path in output.iterdir()] == ["preset.json"]

    assert run("reset-battery", machine).returncode == 0
    assert bytes_with() == (40, 1)
