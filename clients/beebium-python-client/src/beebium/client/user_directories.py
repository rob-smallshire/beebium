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

"""Where Beebium keeps this user's files.

The server and its clients share one per-user directory. Each client's files
are in its ``clients/<name>/``, this client's name being ``python``, and the
rest of it is the server's.
"""

from __future__ import annotations

import json
import logging
import os
import socket
import sys
from pathlib import Path

if sys.platform != "win32":
    import pwd

logger = logging.getLogger(__name__)

_OVERRIDE_VARIABLE = "BEEBIUM_USER_DIRPATH"


def _override_dirpath() -> Path | None:
    override = os.environ.get(_OVERRIDE_VARIABLE)
    return Path(override) if override else None


def user_dirpath() -> Path:
    """The per-user Beebium directory, as the server computes it:

    - macOS: ``~/Library/Application Support/Beebium``
    - Windows: ``%APPDATA%\\Beebium``
    - Linux: ``$XDG_CONFIG_HOME/beebium``, else ``~/.config/beebium``

    BEEBIUM_USER_DIRPATH replaces it, and ``beebium`` in the working directory
    stands in when the platform gives none.
    """
    override = _override_dirpath()
    if override is not None:
        return override
    home = os.environ.get("HOME")
    if sys.platform == "darwin":
        if home:
            return Path(home) / "Library" / "Application Support" / "Beebium"
    elif sys.platform == "win32":
        appdata = os.environ.get("APPDATA")
        if appdata:
            return Path(appdata) / "Beebium"
    else:
        xdg_config = os.environ.get("XDG_CONFIG_HOME")
        if xdg_config:
            return Path(xdg_config) / "beebium"
        try:
            return Path(home or pwd.getpwuid(os.getuid()).pw_dir) / ".config" / "beebium"
        except KeyError:
            pass
    return Path.cwd() / "beebium"


def client_dirpath() -> Path:
    """What this client keeps for this user."""
    return user_dirpath() / "clients" / "python"


def console_dirpath() -> Path:
    """Where beebium-console keeps its records and transcripts.

    Releases up to 0.28.1 kept them in ``~/.beebium/console``, and what is
    there is moved the first time this is asked for. Not when
    BEEBIUM_USER_DIRPATH is set, since the directory it names may not last,
    and not while a machine recorded there runs: its floppy may be in a drive,
    and the server writes to it by its path. Until then that directory serves.
    """
    dirpath = client_dirpath() / "console"
    if _override_dirpath() is None:
        old_dirpath = Path.home() / ".beebium" / "console"
        if not os.path.lexists(dirpath) and _a_recorded_machine_runs(old_dirpath):
            return old_dirpath
        _move_console(old_dirpath, dirpath)
    return dirpath


def _a_recorded_machine_runs(console: Path) -> bool:
    """Whether anything answers where a record in ``console`` says its machine is."""
    for record_filepath in console.glob("*.json"):
        try:
            host, _, port = json.loads(record_filepath.read_text(encoding="utf-8"))["target"].rpartition(":")
            socket.create_connection((host.strip("[]"), int(port)), timeout=1.0).close()
        except (OSError, ValueError, KeyError, TypeError, AttributeError):
            continue
        return True
    return False


def _move_console(old_dirpath: Path, new_dirpath: Path) -> None:
    """Move the console's directory, never over one that is there, and its
    parent's too if that is left empty. Another process may be doing the same."""
    if not old_dirpath.is_dir():
        return
    if os.path.lexists(new_dirpath):
        logger.warning("Left %s where it is: %s already exists", old_dirpath, new_dirpath)
        return
    try:
        new_dirpath.parent.mkdir(parents=True, exist_ok=True)
        old_dirpath.rename(new_dirpath)
    except OSError as e:
        if old_dirpath.is_dir():
            logger.warning("Cannot move %s to %s: %s", old_dirpath, new_dirpath, e)
        return
    # A record names its transcript by its full path.
    for record_filepath in new_dirpath.glob("*.json"):
        try:
            record = json.loads(record_filepath.read_text(encoding="utf-8"))
            transcript = Path(record["transcript_filepath"])
            if not transcript.is_relative_to(old_dirpath):
                continue
            record["transcript_filepath"] = str(new_dirpath / transcript.relative_to(old_dirpath))
            record_filepath.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
        except (OSError, ValueError, KeyError, TypeError) as e:
            logger.warning("Cannot update the transcript's path in %s: %s", record_filepath, e)
    try:
        old_dirpath.parent.rmdir()
    except OSError:
        pass  # something else is kept there
