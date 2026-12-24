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

namespace Beebium.Client.Audio;

/// <summary>A slider and its mute.</summary>
/// <param name="Position">0 to 1, unity; a group's on to <see cref="Loudness.MaximumBoosted"/>.</param>
public readonly record struct MixerSetting(double Position, bool IsMuted = false)
{
    public static readonly MixerSetting Unity = new(1);
}

/// <summary>The sliders' scale.</summary>
public static class Loudness
{
    /// <summary>From just above silence to unity.</summary>
    public const double RangeDb = 40;
    public const double BoostDb = 12;
    public const double MaximumBoosted = 1 + (BoostDb / RangeDb);

    public static float GainOf(double position) =>
        position <= 0 ? 0 : (float)Math.Pow(10, (Math.Min(position, MaximumBoosted) - 1) * RangeDb / 20);

    /// <summary>A position in decibels, as a label reads it.</summary>
    public static string Text(double position)
    {
        if (position <= 0)
        {
            return "Off";
        }
        var decibels = (int)Math.Round((Math.Min(position, MaximumBoosted) - 1) * RangeDb, MidpointRounding.AwayFromZero);
        return decibels > 0 ? $"+{decibels} dB" : $"{decibels} dB";
    }
}

/// <summary>
/// The three-level mixer (client specification 8.2): master, a sub-master
/// for each group the server reports, and the channels of a group that has
/// them. Settings go by name, so they fit whichever machine is connected.
/// Changed on the UI thread; the gains are read by the playing one.
/// </summary>
public sealed class Mixer
{
    private readonly Dictionary<string, MixerSetting> _settings;
    private AudioLayout? _layout;
    private float[] _gains = [];

    public Mixer(IReadOnlyDictionary<string, MixerSetting>? settings = null) =>
        _settings = settings is null ? [] : new Dictionary<string, MixerSetting>(settings);

    public const string Master = "master";
    public static string Group(AudioGroup group) => $"group/{group.Name}";
    public static string Channel(AudioLayout layout, int channel) =>
        $"{Group(layout.Groups[layout.Channels[channel].Group])}/{layout.Channels[channel].Name}";

    /// <summary>Raised when the user changes a setting.</summary>
    public event Action<string, MixerSetting>? Changed;

    public MixerSetting this[string control]
    {
        get => _settings.GetValueOrDefault(control, MixerSetting.Unity);
        set
        {
            _settings[control] = value;
            Recompute();
            Changed?.Invoke(control, value);
        }
    }

    public void SetLayout(AudioLayout layout)
    {
        _layout = layout;
        Recompute();
    }

    /// <summary>
    /// The linear gains wanted now: each channel's, then each stereo
    /// field's, its group's included, then the master's. Safe on any thread.
    /// </summary>
    public ReadOnlySpan<float> Gains => Volatile.Read(ref _gains);

    private void Recompute()
    {
        if (_layout is not { } layout)
        {
            return;
        }
        float GainOf(string control) => this[control] is { IsMuted: false } setting ? Loudness.GainOf(setting.Position) : 0;
        float GroupGain(int group) => GainOf(Group(layout.Groups[group]));
        Volatile.Write(ref _gains,
        [
            .. Enumerable.Range(0, layout.Channels.Count).Select(c => GainOf(Channel(layout, c)) * GroupGain(layout.Channels[c].Group)),
            .. layout.StereoFields.Select(f => GroupGain(f.Group)),
            GainOf(Master),
        ]);
    }
}
