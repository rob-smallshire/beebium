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

using System.Globalization;

namespace Beebium.Client.Audio;

/// <summary>One half of a unipolar field: a mono channel with a slider of its own.</summary>
/// <param name="Shift">0 for the field's low half, 16 for its high.</param>
/// <param name="Group">An index into <see cref="AudioLayout.Groups"/>.</param>
public sealed record AudioChannel(int Field, int Shift, string Name, int Group);

/// <summary>A signed stereo field, mixed as it stands.</summary>
public sealed record StereoField(int Field, int Group);

/// <param name="Channels">Indices of the channels to list beneath the group's own control, in order.</param>
public sealed record AudioGroup(uint Id, string Name, string Description, IReadOnlyList<int> Channels);

/// <summary>
/// What the server says its audio frames hold (client specification 8.1),
/// arranged for mixing: nothing here knows which extensions add sound.
/// </summary>
public sealed record AudioLayout(
    int SampleRate, int FieldCount, IReadOnlyList<AudioGroup> Groups,
    IReadOnlyList<AudioChannel> Channels, IReadOnlyList<StereoField> StereoFields)
{
    public static AudioLayout From(AudioFormat format)
    {
        var groups = format.Groups.Select(g => (g.GroupId, Name: g.GroupName, g.Description)).ToList();
        int GroupFor(uint id)
        {
            var index = groups.FindIndex(g => g.GroupId == id);
            if (index < 0)
            {
                // A group the format does not list still gets a control.
                index = groups.Count;
                groups.Add((id, $"Group {id}", ""));
            }
            return index;
        }

        var channels = new List<AudioChannel>();
        var stereo = new List<StereoField>();
        // Any other encoding is silence, or one that no source uses.
        foreach (var source in format.Sources
            .Where(s => s.SourceIndex < format.SourceCount && s.Encoding == SourceEncoding.Encoding2X16BitSigned)
            .OrderBy(s => s.SourceIndex))
        {
            var (field, group) = ((int)source.SourceIndex, GroupFor(source.GroupId));
            if (source.Bipolar)
            {
                stereo.Add(new StereoField(field, group));
                continue;
            }
            for (var half = 0; half < 2; half++)
            {
                var name = half < source.ChannelNames.Count ? source.ChannelNames[half] : $"{source.SourceName} {half}";
                channels.Add(new AudioChannel(field, half * 16, name, group));
            }
        }
        return new AudioLayout(
            format.SampleRate == 0 ? 48000 : (int)format.SampleRate, (int)format.SourceCount,
            groups.Select((g, i) => new AudioGroup(g.GroupId, g.Name, g.Description, InOrder(channels, i))).ToList(),
            channels, stereo);
    }

    // By number when the names are all numbers, as the MOS's are; else as they come.
    private static List<int> InOrder(List<AudioChannel> channels, int group)
    {
        var mine = Enumerable.Range(0, channels.Count).Where(c => channels[c].Group == group).ToList();
        return mine.All(c => int.TryParse(channels[c].Name, NumberStyles.None, CultureInfo.InvariantCulture, out _))
            ? mine.OrderBy(c => int.Parse(channels[c].Name, CultureInfo.InvariantCulture)).ToList()
            : mine;
    }
}
