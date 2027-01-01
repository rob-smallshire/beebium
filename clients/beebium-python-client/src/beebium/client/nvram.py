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

"""A machine's non-volatile configuration store: what ``*CONFIGURE`` sets.

These are the functions behind ``Beebium.get_nvram``, ``set_nvram_bytes`` and
``configure``, over NonvolatileService.
"""

from __future__ import annotations

from collections.abc import Mapping, Sequence
from dataclasses import dataclass, field

import grpc

from beebium.client._proto import nvram_pb2, nvram_pb2_grpc
from beebium.client.exceptions import NvramError

NvramValue = bool | int | str | Sequence[int]
"""An option's value: a flag, a number, a choice's name, or several numbers."""


@dataclass(frozen=True)
class NvramStore:
    """The non-volatile configuration store as it was read.

    ``present`` is False on a machine with none; the rest is then empty.
    """

    present: bool
    vocabulary: str
    """The firmware whose options these are, e.g. ``acorn-mos-3``."""
    bytes: bytes
    configuration: Mapping[str, str] = field(default_factory=dict)
    """Every option's value as text, by key, e.g. ``{"boot": "false", "mode": "7"}``."""


def get_store(stub: nvram_pb2_grpc.NonvolatileServiceStub) -> NvramStore:
    response = stub.GetStore(nvram_pb2.GetStoreRequest())
    return NvramStore(
        present=response.present,
        vocabulary=response.vocabulary,
        bytes=response.bytes,
        configuration=dict(sorted(response.configuration.items())),
    )


def set_bytes(stub: nvram_pb2_grpc.NonvolatileServiceStub, values: Mapping[int, int]) -> str:
    for address, value in values.items():
        if not 0 <= value <= 0xFF or not 0 <= address <= 0xFF:
            raise NvramError(f"byte {address} cannot be set to {value}: "
                             "both must be from 0 to 255")
    try:
        return stub.SetBytes(nvram_pb2.SetBytesRequest(bytes=values)).message
    except grpc.RpcError as e:
        raise _error(e) from e


def set_configuration(stub: nvram_pb2_grpc.NonvolatileServiceStub,
                      options: Mapping[str, NvramValue]) -> str:
    request = nvram_pb2.SetConfigurationRequest(
        configuration={key: _text(value) for key, value in options.items()})
    try:
        return stub.SetConfiguration(request).message
    except grpc.RpcError as e:
        raise _error(e) from e


def _text(value: NvramValue) -> str:
    """The service's text form of a value."""
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, str | int):
        return str(value)
    return ",".join(str(item) for item in value)


def _error(e: grpc.RpcError) -> Exception:
    """The server's refusal as an NvramError; any other failure as it came."""
    if e.code() in (grpc.StatusCode.INVALID_ARGUMENT, grpc.StatusCode.FAILED_PRECONDITION):
        return NvramError(e.details())
    return e
