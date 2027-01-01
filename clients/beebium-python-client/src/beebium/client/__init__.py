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

"""
Beebium - Python client for the Beebium BBC Micro emulator.

Usage:
    from beebium.client import Beebium

    # Connect to an existing server
    with Beebium.connect() as bbc:
        bbc.debugger.stop()
        print(f"PC = ${bbc.cpu.pc:04X}")

    # Launch and manage a server
    with Beebium.launch(mos_filepath="acorn-mos_1_20.rom") as bbc:
        bbc.keyboard.type("PRINT 42")
        bbc.keyboard.press_return()
"""

# gRPC's fork support must be settled before anything imports grpc, so this
# comes first. The client forks only to exec at once (launching a server,
# running a subcommand) and never uses gRPC in a child, so the support buys
# nothing; but with it on, every real fork() made while a channel is busy
# runs gRPC's fork handlers in the child, which on the macOS x86_64 CI lane
# killed children with SIGPIPE before they could exec. That arises only where
# a child really is forked: on macOS, or on Linux with a preexec_fn or
# os.fork() -- Linux subprocess otherwise uses vfork(), which runs no fork
# handlers. The setting is made on every platform all the same. setdefault,
# so a program that wants fork support can still ask for it. Every other entry point --
# the pytest plugin, the generated stubs, the beebium.ext adapters -- imports
# this package first.
import os as _os

_os.environ.setdefault("GRPC_ENABLE_FORK_SUPPORT", "false")

from beebium.client._proto.protocol_fingerprint import PROTOCOL_FINGERPRINT
from beebium.client._version import __version__
from beebium.client.audio import (
    AudioChunk,
    AudioFormat,
    AudioSource,
    ChannelGroup,
    SourceEncoding,
)
from beebium.client.client import Beebium
from beebium.client.econet import (
    AdlcStatus,
    EconetEvent,
    EconetFrameInfo,
    EconetStatus,
    HandshakeStatus,
)
from beebium.client.econet_transport import TransportInfo
from beebium.client.exceptions import (
    BeebiumError,
    CassetteError,
    ConnectionError,
    CreateTapeError,
    DebuggerError,
    DiscError,
    EconetError,
    ExtensionAdapterNotInstalledError,
    ExtensionAmbiguousError,
    ExtensionError,
    ExtensionNotLoadedError,
    InvalidConditionError,
    MemoryAccessError,
    NvramError,
    ProtocolMismatchError,
    ServerNotFoundError,
    ServerStartupError,
    TimeoutError,
)
from beebium.client.nvram import NvramStore
from beebium.client.extension import (
    EconetTransportAdapter,
    ExtensionAdapter,
    PeripheralExtensionAdapter,
)
from beebium.client.extension_ui import (
    Button,
    Choice,
    Control,
    ControlKind,
    DispatchResult,
    Group,
    Indicator,
    IndicatorState,
    Label,
    SubscriptionHandle,
    TextInput,
    Toggle,
    View,
)
from beebium.client.extensions import (
    Attachment,
    AttachmentPointInfo,
    ExtensionInfo,
    Extensions,
    ParameterChoiceInfo,
    ParameterFieldInfo,
    ParameterGroupInfo,
    ParameterSchemaInfo,
    StorageDevice,
    StorageKind,
)
from beebium.client.host import (
    host_identifier,
    is_local_host,
    local_host_fingerprint,
)
from beebium.client.installation import ServerInstallation
from beebium.client.system import (
    AdvertisementState,
    DescriptionPlaceholder,
    DescriptionTemplateReport,
    MachineDescriptionChange,
    MachineDescriptionPreview,
    MachineIdentity,
    Provenance,
    ResetKind,
    SavedMachine,
    ServerStatus,
    ServerStatusEvent,
    ShutdownConditionStatus,
    ShutdownMode,
    ShutdownResponse,
)

# Default gRPC port for beebium servers (0xBEEB = 48875)
DEFAULT_GRPC_PORT = 0xBEEB

__all__ = [
    "AdlcStatus",
    "AdvertisementState",
    "Attachment",
    "AttachmentPointInfo",
    "AudioChunk",
    "AudioFormat",
    "AudioSource",
    "Beebium",
    "BeebiumError",
    "Button",
    "ChannelGroup",
    "Choice",
    "ConnectionError",
    "Control",
    "ExtensionInfo",
    "Extensions",
    "host_identifier",
    "PROTOCOL_FINGERPRINT",
    "is_local_host",
    "local_host_fingerprint",
    "ProtocolMismatchError",
    "ServerInstallation",
    "ControlKind",
    "DebuggerError",
    "DEFAULT_GRPC_PORT",
    "CassetteError",
    "CreateTapeError",
    "DiscError",
    "DispatchResult",
    "EconetError",
    "EconetEvent",
    "EconetFrameInfo",
    "EconetStatus",
    "EconetTransportAdapter",
    "ExtensionAdapter",
    "PeripheralExtensionAdapter",
    "ExtensionAdapterNotInstalledError",
    "ExtensionAmbiguousError",
    "ExtensionError",
    "ExtensionNotLoadedError",
    "Group",
    "HandshakeStatus",
    "Indicator",
    "IndicatorState",
    "Label",
    "MachineIdentity",
    "DescriptionTemplateReport",
    "MachineDescriptionChange",
    "MachineDescriptionPreview",
    "MemoryAccessError",
    "NvramError",
    "NvramStore",
    "DescriptionPlaceholder",
    "ParameterChoiceInfo",
    "ParameterFieldInfo",
    "ParameterGroupInfo",
    "ParameterSchemaInfo",
    "Provenance",
    "ServerNotFoundError",
    "ServerStartupError",
    "ResetKind",
    "SavedMachine",
    "ServerStatus",
    "ServerStatusEvent",
    "ShutdownConditionStatus",
    "ShutdownMode",
    "ShutdownResponse",
    "SourceEncoding",
    "StorageDevice",
    "StorageKind",
    "SubscriptionHandle",
    "TextInput",
    "TimeoutError",
    "Toggle",
    "TransportInfo",
    "View",
    "__version__",
]
