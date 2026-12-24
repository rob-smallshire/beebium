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

using Beebium.Client.Storage;

namespace Beebium.Tests.Storage;

public sealed class DeckPanelTests
{
    private static DeckStatus Deck(TapeTransport transport = TapeTransport.Stopped, bool isMotorOn = false) => new()
    {
        HasCassetteInterface = true,
        TapeInserted = true,
        Transport = transport,
        MotorOn = isMotorOn,
        Tape = new TapeMetadata { Format = "UEF", Recordable = true },
    };

    private static string Down(DeckStatus deck) => string.Join(", ", Enum.GetValues<DeckKey>()
        .Select(k => (Key: k, State: DeckPanel.KeyState(k, deck))).Where(k => k.State.IsDown).Select(k => $"{k.Key} {k.State.Motion}"));

    [Theory]
    [InlineData(TapeTransport.Stopped, true, "", "Stopped")]
    [InlineData(TapeTransport.Playing, false, "Play None", "Playing, motor off")]
    [InlineData(TapeTransport.Playing, true, "Play Playing", "Playing")]
    [InlineData(TapeTransport.Recording, false, "Play None, Record None", "Recording, motor off")]
    [InlineData(TapeTransport.Recording, true, "Play Recording, Record Recording", "Recording")]
    [InlineData(TapeTransport.Rewinding, false, "Rewind Winding", "Rewinding")]
    [InlineData(TapeTransport.FastForwarding, true, "FastForward Winding", "Fast forwarding")]
    public void The_key_down_is_the_transport_and_its_colour_is_motion(TapeTransport transport, bool isMotorOn, string down, string text)
    {
        var deck = Deck(transport, isMotorOn);
        Assert.Equal(down, Down(deck));
        Assert.Equal(text, DeckPanel.StateText(deck));
        Assert.All(Enum.GetValues<DeckKey>(), k => Assert.True(DeckPanel.KeyState(k, deck).IsEnabled));
    }

    [Fact]
    public void A_key_is_greyed_for_what_the_deck_cannot_do_with_the_servers_reason()
    {
        var deck = Deck();
        deck.Tape.Recordable = false;
        deck.Tape.RecordRefusal = "A CSW is read only.";
        deck.AppendRefusal = "The map is not ready.";
        Assert.Equal(new DeckKeyState(false, false, TapeMotion.None, "A CSW is read only."), DeckPanel.KeyState(DeckKey.Record, deck));
        Assert.Equal("The map is not ready.", DeckPanel.KeyState(DeckKey.ToAppendPoint, deck).Hint);
        Assert.True(DeckPanel.KeyState(DeckKey.Play, deck).IsEnabled);
    }

    [Fact]
    public void A_live_input_can_only_play_stop_and_be_ejected()
    {
        var deck = Deck();
        deck.Tape = new TapeMetadata { Format = "LIVE" };
        deck.AppendRefusal = "It is live.";
        Assert.Equal([DeckKey.Stop, DeckKey.Play, DeckKey.Eject],
            Enum.GetValues<DeckKey>().Where(k => DeckPanel.KeyState(k, deck).IsEnabled));
    }

    [Theory]
    [InlineData(0, "0:00")]
    [InlineData(59.99, "0:59")]
    [InlineData(725, "12:05")]
    [InlineData(5400, "90:00")]
    public void The_counter_runs_on_past_an_hour(double seconds, string text) => Assert.Equal(text, DeckPanel.Counter(seconds));

    [Fact]
    public void The_description_has_what_is_known_and_never_the_tool_that_made_it()
    {
        Assert.Equal("UEF - Elite - BBC Model B", DeckPanel.Description(
            new TapeMetadata { Format = "UEF", Title = "Elite", TargetMachine = "BBC Model B", Origin = "MakeUEF V1.9" }));
        Assert.Equal("WAV - 44.1 kHz - left channel", DeckPanel.Description(
            new TapeMetadata { Format = "WAV", SampleRate = 44100, Channel = "left" }));
    }

    [Fact]
    public void The_bar_is_coloured_where_any_second_beneath_a_pixel_has_signal()
    {
        byte[] levels = [0, 255, 127, 0, 0, 0, 128, 200];
        Assert.Equal([(1, 1), (6, 2)], DeckPanel.SignalRuns(levels, 8, 8));
        Assert.Equal([(2, 2), (12, 4)], DeckPanel.SignalRuns(levels, 8, 16));
        Assert.Equal([(0, 1), (3, 1)], DeckPanel.SignalRuns(levels, 8, 4));
        Assert.Empty(DeckPanel.SignalRuns([], 8, 8));
        Assert.Empty(DeckPanel.SignalRuns(levels, 0, 8));
    }
}
