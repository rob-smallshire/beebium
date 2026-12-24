// Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
//
// This file is part of Beebium.
//
// Beebium is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. Beebium is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with Beebium.
// If not, see <https://www.gnu.org/licenses/>.

using System.Buffers.Binary;

namespace Beebium.Client.Audio;

/// <summary>A sound device's mix format, from its WAVEFORMATEX or WAVEFORMATEXTENSIBLE.</summary>
public readonly record struct OutputFormat(int Channels, int SampleRate, int BitsPerSample, bool IsFloat)
{
    private const ushort TagFloat = 3, TagExtensible = 0xFFFE;
    private const int ExtensibleSize = 40, SubFormatOffset = 24;
    private static readonly Guid SubFormatFloat = new("00000003-0000-0010-8000-00aa00389b71");

    /// <summary>The size of the plain structure, which every format has at least.</summary>
    public const int PlainSize = 18;

    public static OutputFormat Read(ReadOnlySpan<byte> format)
    {
        var tag = BinaryPrimitives.ReadUInt16LittleEndian(format);
        return new OutputFormat(
            BinaryPrimitives.ReadUInt16LittleEndian(format[2..]),
            BinaryPrimitives.ReadInt32LittleEndian(format[4..]),
            BinaryPrimitives.ReadUInt16LittleEndian(format[14..]),
            tag == TagFloat || (tag == TagExtensible && format.Length >= ExtensibleSize
                && new Guid(format.Slice(SubFormatOffset, 16)) == SubFormatFloat));
    }

    /// <summary>
    /// Whether the renderer's stereo floats can go straight to the device.
    /// If not, Windows is asked to convert them, rate and all.
    /// </summary>
    public bool Takes(int sampleRate) => this == new OutputFormat(2, sampleRate, 32, true);

    /// <summary>The renderer's own format, as a WAVEFORMATEX.</summary>
    public static byte[] StereoFloat(int sampleRate) => Float(sampleRate, 2);

    public static byte[] Float(int sampleRate, int channels)
    {
        var frameSize = channels * sizeof(float);
        var format = new byte[PlainSize];
        BinaryPrimitives.WriteUInt16LittleEndian(format, TagFloat);
        BinaryPrimitives.WriteUInt16LittleEndian(format.AsSpan(2), (ushort)channels);
        BinaryPrimitives.WriteInt32LittleEndian(format.AsSpan(4), sampleRate);
        BinaryPrimitives.WriteInt32LittleEndian(format.AsSpan(8), sampleRate * frameSize);
        BinaryPrimitives.WriteUInt16LittleEndian(format.AsSpan(12), (ushort)frameSize);
        BinaryPrimitives.WriteUInt16LittleEndian(format.AsSpan(14), 32);
        return format;
    }
}
