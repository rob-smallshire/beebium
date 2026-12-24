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

"""Tests for the AudioService client (bbc.audio).

The conversion test is server-free (builds an audio_pb2.AudioFormat directly).
The integration tests launch a real server and read the format and a chunk.
"""

from __future__ import annotations

import struct
import time

import pytest

from beebium.client._proto import audio_pb2
from beebium.client.audio import (
    AudioChunk,
    AudioFormat,
    AudioSource,
    SourceEncoding,
    _audio_format_from_proto,
)

pytestmark = pytest.mark.smoke

# --------------------------------------------------------------------------
# Server-free conversion test
# --------------------------------------------------------------------------


def test_audio_format_from_proto_maps_sources_and_encoding():
    # The SN76489 uses two ENCODING_2X16BIT_SIGNED fields.
    proto = audio_pb2.AudioFormat(sample_rate=48000, source_count=2)
    proto.sources.add(
        source_index=0,
        source_name="SN76489",
        encoding=audio_pb2.ENCODING_2X16BIT_SIGNED,
        channel_names=["3", "2"],
        group_id=1,
    )
    proto.sources.add(
        source_index=1,
        source_name="SN76489",
        encoding=audio_pb2.ENCODING_2X16BIT_SIGNED,
        channel_names=["1", "0"],
        group_id=1,
    )
    fmt = _audio_format_from_proto(proto)

    assert isinstance(fmt, AudioFormat)
    assert fmt.sample_rate == 48000
    assert fmt.source_count == 2
    assert len(fmt.sources) == 2
    source = fmt.sources[0]
    assert isinstance(source, AudioSource)
    assert source.source_name == "SN76489"
    assert source.encoding is SourceEncoding.ENCODING_2X16BIT_SIGNED
    assert source.channel_names == ("3", "2")
    assert fmt.sources[1].channel_names == ("1", "0")
    assert source.bipolar is False


def test_format_from_proto_carries_bipolar():
    proto = audio_pb2.AudioFormat(
        sample_rate=48000,
        source_count=4,
        sources=[
            audio_pb2.AudioSource(
                source_index=2,
                source_name="Music5000",
                encoding=audio_pb2.ENCODING_2X16BIT_SIGNED,
                channel_names=["L", "R"],
                group_id=2,
                bipolar=True,
            ),
            audio_pb2.AudioSource(source_index=3, encoding=audio_pb2.ENCODING_SILENCE),
        ],
    )
    fmt = _audio_format_from_proto(proto)
    assert fmt.sources[0].bipolar is True
    assert fmt.sources[1].bipolar is False
    assert fmt.sources[1].source_name == ""


# --------------------------------------------------------------------------
# Integration tests (real server)
# --------------------------------------------------------------------------


def test_format_reports_sample_rate_and_sources(bbc):
    fmt = bbc.audio.format
    assert fmt.sample_rate > 0
    assert fmt.source_count >= 1
    # A BBC always has the SN76489 internal sound chip as a source.
    assert any("SN76489" in s.source_name for s in fmt.sources)


def test_subscribe_yields_a_chunk(bbc):
    chunk = next(bbc.audio.subscribe(chunk_size=256))
    assert isinstance(chunk, AudioChunk)
    assert chunk.sample_count > 0
    assert isinstance(chunk.samples, bytes)
    # samples is sample_count x source_count x 4 bytes.
    expected = chunk.sample_count * bbc.audio.format.source_count * 4
    assert len(chunk.samples) == expected


def test_chunk_unpacks_according_to_format(bbc):
    """Unpack a chunk using GetAudioFormat, exercising the wire contract."""
    fmt = bbc.audio.format
    # The SN76489 is delivered as two 2x16 signed fields.
    sn_sources = [s for s in fmt.sources if s.source_name == "SN76489"]
    assert len(sn_sources) == 2
    assert all(
        s.encoding is SourceEncoding.ENCODING_2X16BIT_SIGNED for s in sn_sources
    )

    chunk = next(bbc.audio.subscribe(chunk_size=256))
    stride = fmt.source_count * 4  # bytes per sample across all source fields
    assert len(chunk.samples) >= chunk.sample_count * stride
    for i in range(chunk.sample_count):
        base = i * stride
        # Unpack each SN source field as two little-endian signed 16-bit channels.
        for s in sn_sources:
            off = base + s.source_index * 4
            left, right = struct.unpack_from("<2h", chunk.samples, off)
            # Values are signed 16-bit; silence is 0.
            assert -32768 <= left <= 32767
            assert -32768 <= right <= 32767


@pytest.mark.parametrize("mos_channel", [0, 1, 2, 3])
def test_sound_n_is_heard_on_the_channel_named_n(bbc, mos_channel):
    """The channel names, and Sound's MOS numbers, are those of the SOUND statement."""
    def sounding() -> list[int]:
        state = bbc.sound.state()
        return [n for n in range(4) if not state.mos_channel(n).is_silent]

    def wait_until_sounding(channels: list[int]) -> None:
        deadline = time.monotonic() + 10.0
        while (now := sounding()) != channels:
            assert time.monotonic() < deadline, f"channels {now} sound, not {channels}"
            time.sleep(0.05)

    bbc.basic.wait_for_prompt()
    wait_until_sounding([])  # the start-up beep, on channel 3, is over
    # Pitch 4 is white noise on channel 0 and a low note on the others; a
    # duration of -1 plays until something stops it.
    bbc.basic.type_and_enter(f"SOUND {mos_channel},-15,4,-1")
    wait_until_sounding([mos_channel])

    fmt = bbc.audio.format
    stride = fmt.source_count * 4
    # The stream opens with what the server buffered before anyone listened, up
    # to a second of it and older than the sound.
    backlog = 60_000
    heard = set()
    received = 0
    for chunk in bbc.audio.subscribe(chunk_size=1024):
        received += chunk.sample_count
        if received <= backlog:
            continue
        for base in range(0, chunk.sample_count * stride, stride):
            for source in fmt.sources:
                if source.source_name != "SN76489":
                    continue
                pair = struct.unpack_from("<2h", chunk.samples, base + source.source_index * 4)
                heard.update(name for name, value in zip(source.channel_names, pair, strict=True) if value)
        if received >= backlog + 9600:  # a fifth of a second
            break
    assert heard == {str(mos_channel)}
