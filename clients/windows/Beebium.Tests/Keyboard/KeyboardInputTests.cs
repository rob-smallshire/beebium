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

using Beebium.Client.Keyboard;

namespace Beebium.Tests.Keyboard;

/// <summary>Windows key messages to wire events: frontend-modifier-keys.md R1 to R11 and the AltGr rule.</summary>
public sealed class KeyboardInputTests
{
    /// <summary>Enough of a German layout to tell the characters apart.</summary>
    private sealed class FakeHost : IHostKeyboard
    {
        public bool IsCapsLockOn { get; set; }

        public string CharacterFor(HostKeyEvent key, bool shift, bool altGr) => (key.Code, shift, altGr) switch
        {
            ("KeyQ", _, true) => "@",
            (_, _, true) => "",
            ("KeyA", false, _) => "a",
            ("KeyA", true, _) => "A",
            ("KeyQ", false, _) => "q",
            ("Digit7", true, _) => "/",
            ("Digit7", false, _) => "7",
            ("Digit2", true, _) => "\"",
            ("Quote", false, _) => "'",
            _ => "",
        };
    }

    private const uint A = 65, Q = 16, Seven = 36, Slash = 104, Two = 49, At = 71, ShiftLock = 80;

    private static readonly HostKeyEvent
        KeyA = new(0x1E, false), KeyQ = new(0x10, false), Digit7 = new(0x08, false), Digit2 = new(0x03, false),
        ShiftLeft = new(0x2A, false), ShiftRight = new(0x36, false), CtrlLeft = new(0x1D, false), CtrlRight = new(0x1D, true),
        AltLeft = new(0x38, false), AltRight = new(0x38, true), WinLeft = new(0x5B, true),
        F11 = new(0x57, false), F12 = new(0x58, false), Pause = new(0x45, false), CapsLock = new(0x3A, false);

    private readonly FakeHost _host = new();
    private readonly Queue<Action> _afterPostedInput = new();
    private readonly List<WireEvent> _sent = [];
    private readonly KeyboardInput _input;

    public KeyboardInputTests()
    {
        _input = new KeyboardInput(_host, _afterPostedInput.Enqueue);
        _input.Attach(Table, _sent.AddRange);
    }

    private static readonly BbcKeyTable Table = new(
    [
        new("", 0, false, "Shift"), new("", 1, false, "Ctrl"), new("a", A, false, "a"), new("A", A, true, "A"),
        new("q", Q, false, "q"), new("7", Seven, false, "7"), new("'", Seven, true, "'"), new("/", Slash, false, "/"),
        new("\"", Two, true, "\""), new("@", At, false, "@"), new("", ShiftLock, false, "Shift Lock"),
    ]);

    private static WireEvent Down(uint ik) => new(WireAction.KeyDown, ik);
    private static WireEvent Up(uint ik) => new(WireAction.KeyUp, ik);
    private static readonly WireEvent BreakDown = new(WireAction.BreakDown), BreakUp = new(WireAction.BreakUp);
    private const uint Shift = BbcKeyTable.ShiftIk, Ctrl = BbcKeyTable.CtrlIk;

    private void DrainPostedInput()
    {
        while (_afterPostedInput.TryDequeue(out var action))
        {
            action();
        }
    }

    [Fact]
    public void A_character_rides_the_users_shift_when_it_gives_the_right_face()
    {
        _input.KeyPress(ShiftLeft);
        Assert.True(_input.KeyPress(KeyA));
        _input.KeyRelease(KeyA);
        _input.KeyRelease(ShiftLeft);
        Assert.Equal([Down(Shift), Down(A), Up(A), Up(Shift)], _sent);
    }

    [Fact]
    public void A_character_that_must_be_unshifted_lifts_shift_and_puts_it_back()
    {
        _input.KeyPress(ShiftLeft);
        _input.KeyPress(Digit7);      // Shift+7 types / on this layout
        _input.KeyRelease(Digit7);
        _input.KeyRelease(ShiftLeft);
        Assert.Equal([Down(Shift), Up(Shift), Down(Slash), Up(Slash), Down(Shift), Up(Shift)], _sent);
    }

    [Fact]
    public void Shift_released_before_its_key_leaves_nothing_down()
    {
        _input.KeyPress(ShiftLeft);
        _input.KeyPress(Digit2);
        _input.KeyRelease(ShiftLeft);
        _input.KeyRelease(Digit2);
        Assert.Equal([Down(Shift), Down(Two), Up(Shift), Up(Two)], _sent);
    }

    [Fact]
    public void Left_and_right_shift_are_two_keys_and_one_BBC_shift()
    {
        _input.KeyPress(ShiftLeft);
        _input.KeyPress(ShiftRight);
        _input.KeyRelease(ShiftLeft);
        Assert.Equal([Down(Shift)], _sent);
        _input.KeyRelease(ShiftRight);
        Assert.Equal([Down(Shift), Up(Shift)], _sent);
    }

    [Fact]
    public void Auto_repeat_is_taken_and_not_sent()
    {
        _input.KeyPress(KeyA);
        Assert.True(_input.KeyPress(KeyA with { IsRepeat = true }));
        Assert.Equal([Down(A)], _sent);
    }

    [Fact]
    public void A_release_of_a_key_never_pressed_sends_nothing()
    {
        Assert.False(_input.KeyRelease(KeyA));
        Assert.Empty(_sent);
    }

    [Fact]
    public void Focus_loss_releases_everything_and_forgets_the_modifiers()
    {
        _input.KeyPress(ShiftLeft);
        _input.KeyPress(KeyA);
        _input.ReleaseAll();
        Assert.Equal([Down(Shift), Down(A), Up(A), Up(Shift)], _sent);
        _sent.Clear();
        _input.KeyRelease(KeyA);
        _input.KeyRelease(ShiftLeft);
        _input.KeyPress(KeyA);        // unshifted now
        Assert.Equal([Down(A)], _sent);
    }

    [Fact]
    public void A_left_ctrl_goes_down_once_the_posted_input_is_seen()
    {
        Assert.True(_input.KeyPress(CtrlLeft));
        Assert.Empty(_sent);
        DrainPostedInput();
        Assert.Equal([Down(Ctrl)], _sent);
    }

    [Fact]
    public void A_key_straight_after_ctrl_finds_ctrl_down()
    {
        _input.KeyPress(CtrlLeft);
        _input.KeyPress(KeyA);
        DrainPostedInput();
        Assert.Equal([Down(Ctrl), Down(A)], _sent);
    }

    [Fact]
    public void A_tap_of_ctrl_inside_one_batch_is_still_a_tap()
    {
        _input.KeyPress(CtrlLeft);
        _input.KeyRelease(CtrlLeft);
        DrainPostedInput();
        Assert.Equal([Down(Ctrl), Up(Ctrl)], _sent);
    }

    [Fact]
    public void AltGr_types_its_character_and_never_presses_ctrl()
    {
        _input.KeyPress(CtrlLeft);    // the false Ctrl
        _input.KeyPress(AltRight);
        DrainPostedInput();
        Assert.True(_input.KeyPress(KeyQ));
        _input.KeyRelease(KeyQ);
        _input.KeyRelease(CtrlLeft);
        _input.KeyRelease(AltRight);
        Assert.Equal([Down(At), Up(At)], _sent);
        _sent.Clear();
        _input.KeyPress(KeyQ);
        Assert.Equal([Down(Q)], _sent);
    }

    [Fact]
    public void AltGr_with_a_key_that_types_nothing_is_Alt()
    {
        _input.KeyPress(CtrlLeft);
        _input.KeyPress(AltRight);
        _input.KeyPress(F12);
        _input.KeyRelease(F12);
        Assert.Equal([BreakDown, BreakUp], _sent);
    }

    [Fact]
    public void A_right_ctrl_is_never_mistaken_for_AltGr()
    {
        _input.KeyPress(CtrlRight);
        Assert.Equal([Down(Ctrl)], _sent);
    }

    [Fact]
    public void Break_is_Pause_or_Alt_F12_and_not_F12()
    {
        _input.KeyPress(Pause);
        _input.KeyRelease(Pause);
        _input.KeyPress(AltLeft);
        _input.KeyPress(F12);
        _input.KeyRelease(F12);
        _input.KeyRelease(AltLeft);
        Assert.Equal([BreakDown, BreakUp, BreakDown, BreakUp], _sent);
        Assert.False(_input.KeyPress(F12));
    }

    [Fact]
    public void Ctrl_Alt_F12_is_Ctrl_Break_in_either_order()
    {
        _input.KeyPress(CtrlLeft);
        _input.KeyPress(AltLeft);
        _input.KeyPress(F12);
        Assert.Equal([Down(Ctrl), BreakDown], _sent);
        _input.ReleaseAll();
        _sent.Clear();

        _input.KeyPress(AltLeft);
        _input.KeyPress(CtrlLeft);
        DrainPostedInput();
        Assert.Empty(_sent);          // part of a host chord until a key the machine takes comes
        _input.KeyPress(F12);
        Assert.Equal([Down(Ctrl), BreakDown], _sent);
    }

    [Fact]
    public void Alt_and_Win_chords_are_the_windows_but_for_the_mappings_own()
    {
        _input.KeyPress(AltLeft);
        Assert.False(_input.KeyPress(KeyA));
        Assert.True(_input.KeyPress(F11));
        _input.ReleaseAll();
        Assert.Equal([Down(ShiftLock), Up(ShiftLock)], _sent);
        _sent.Clear();
        _input.KeyPress(WinLeft);
        Assert.False(_input.KeyPress(ShiftLeft));
        Assert.False(_input.KeyPress(KeyA));
        Assert.Empty(_sent);
    }

    [Fact]
    public void A_shortcut_lifts_the_shift_that_was_on_its_way_down()
    {
        _input.KeyPress(ShiftLeft);
        _input.KeyPress(AltLeft);
        _input.YieldToWindow();
        Assert.Equal([Down(Shift), Up(Shift)], _sent);
    }

    [Fact]
    public void Caps_Lock_is_synchronised_and_never_held()
    {
        _input.SetGuestReady(true);
        _host.IsCapsLockOn = true;
        Assert.True(_input.KeyPress(CapsLock));
        _input.KeyRelease(CapsLock);
        Assert.Equal([new(WireAction.CapsLockSync, 0, false), new(WireAction.CapsLockSync, 0, true)], _sent);
    }

    [Fact]
    public void Between_a_reset_and_readiness_no_sync_is_sent()
    {
        _input.SetGuestReady(true);
        _input.SetGuestReady(false);
        _sent.Clear();
        _input.KeyPress(CapsLock);
        _input.SyncCapsLock();
        Assert.Empty(_sent);
        _input.SetGuestReady(true);
        _input.SetGuestReady(true);
        Assert.Single(_sent);
    }

    [Fact]
    public void Changing_the_mapping_releases_what_the_old_one_pressed()
    {
        _input.KeyPress(KeyA);
        _input.SetMapping(BuiltInMappings.All.Single(m => m.Name == "Thrust"));
        Assert.Equal([Down(A), Up(A)], _sent);
    }

    [Fact]
    public void Detached_nothing_is_the_machines()
    {
        _input.KeyPress(KeyA);
        _input.Detach();
        Assert.Equal([Down(A), Up(A)], _sent);
        Assert.False(_input.KeyPress(KeyA));
        Assert.Equal(2, _sent.Count);
    }

    [Fact]
    public async Task A_click_adds_the_shift_it_needs_and_takes_only_that_away()
    {
        Assert.True(await _input.Tap("Break", withShift: true));
        Assert.Equal([Down(Shift), BreakDown, BreakUp, Up(Shift)], _sent);
        _sent.Clear();
        _input.KeyPress(ShiftLeft);
        await _input.Tap("Break", withShift: true);
        Assert.Equal([Down(Shift), BreakDown, BreakUp], _sent);
        _input.KeyRelease(ShiftLeft);
        Assert.Equal(Up(Shift), _sent[^1]);
    }

    [Fact]
    public async Task A_clicked_key_let_go_with_the_rest_is_not_let_go_twice()
    {
        var tap = _input.Tap("a");
        _input.ReleaseAll();
        await tap;
        Assert.Equal([Down(A), Up(A)], _sent);
    }

    [Fact]
    public async Task A_click_cannot_fight_a_synchronised_caps_lock_or_press_what_is_not_there()
    {
        Assert.False(await _input.Tap("Caps Lock"));
        Assert.False(await _input.Tap("No Such Key"));
        Assert.Empty(_sent);
    }

    [Fact]
    public void A_mappings_labelled_keys_are_listed_and_its_switches_kept()
    {
        var rows = KeyRow.For(BuiltInMappings.Logical, BbcKeyTable.Empty);
        Assert.Contains(rows, r => r.BbcKey == "Break" && r.Action == "Break");
        Assert.DoesNotContain(rows, r => r.HostKey.Length == 0);
        // The machine here has no Copy key.
        Assert.DoesNotContain(KeyRow.For(BuiltInMappings.Logical, Table), r => r.BbcKey == "Copy");

        var game = BuiltInMappings.All.First(m => m.Switches.Count > 0);
        var (key, isOff) = game.Switches.First();
        Assert.Equal(!isOff, game.WithKeySwitchedOff(key, !isOff).Switches[key]);
    }

    [Fact]
    public void While_text_is_selected_the_modifiers_or_every_key_are_the_windows()
    {
        _input.AreModifiersWithheld = true;
        Assert.False(_input.KeyPress(ShiftLeft));
        Assert.True(_input.KeyPress(KeyA));
        _input.KeyRelease(KeyA);
        _input.KeyRelease(ShiftLeft);
        Assert.Equal(2, _sent.Count(e => e.IkNumber == A));

        _input.IsWithheld = true;
        _sent.Clear();
        Assert.False(_input.KeyPress(KeyA));
        Assert.False(_input.KeyRelease(KeyA));
        Assert.Empty(_sent);
    }
}
