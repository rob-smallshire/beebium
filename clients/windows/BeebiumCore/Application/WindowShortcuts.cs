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

namespace Beebium.Client.Application;

/// <summary>What an application shortcut does.</summary>
public enum WindowCommand
{
    ShowMachines,
    NewMachine,
    OpenMachine,
    Connect,
    Save,
    SaveAs,
    CloseWindow,
    Quit,
    FullScreen,
    Sidebar,
    Paste,
    Copy,
    CopyColumns,
    CopyGraphicsText,
    SelectText,
    SwitchMapping,
    // The sidebar's modes, in their order.
    StorageMode,
    MemoryMode,
    PeripheralsMode,
    VideoMode,
    SoundMode,
    KeyboardMode,
    ProcessorMode,
    NetworkMode,
}

/// <summary>
/// One shortcut: a modifier set and a key named as Windows' VirtualKey names
/// it, with the W3C code of the key where a US keyboard has it, for checking
/// against the mapping files.
/// </summary>
public sealed record WindowShortcut(WindowCommand Command, Keyboard.HostModifiers Modifiers, string Key, string Code)
{
    public string Text => string.Join('+', new[]
    {
        Modifiers.HasFlag(Keyboard.HostModifiers.Meta) ? "Win" : null,
        Modifiers.HasFlag(Keyboard.HostModifiers.Control) ? "Ctrl" : null,
        Modifiers.HasFlag(Keyboard.HostModifiers.Alt) ? "Alt" : null,
        Modifiers.HasFlag(Keyboard.HostModifiers.Shift) ? "Shift" : null,
        Key.Replace("Number", "", StringComparison.Ordinal),
    }.OfType<string>());
}

/// <summary>
/// The client's shortcuts, as data (frontend-modifier-keys.md R12). The BBC
/// Micro has Ctrl and Shift and nothing else, so every form carries Alt or
/// Win: the keys the machine can be sent stay its own. Windows keeps most
/// Win chords for itself and Ctrl+Alt is AltGr, so the forms are Alt chords.
/// </summary>
public static class WindowShortcuts
{
    private const Keyboard.HostModifiers Alt = Keyboard.HostModifiers.Alt;

    public static readonly IReadOnlyList<WindowShortcut> All =
    [
        new(WindowCommand.ShowMachines, Alt, "H", "KeyH"),
        new(WindowCommand.NewMachine, Alt, "N", "KeyN"),
        new(WindowCommand.OpenMachine, Alt, "O", "KeyO"),
        new(WindowCommand.Connect, Alt | Keyboard.HostModifiers.Shift, "O", "KeyO"),
        new(WindowCommand.Save, Alt, "S", "KeyS"),
        new(WindowCommand.SaveAs, Alt | Keyboard.HostModifiers.Shift, "S", "KeyS"),
        new(WindowCommand.CloseWindow, Alt, "W", "KeyW"),
        new(WindowCommand.Quit, Alt, "Q", "KeyQ"),
        new(WindowCommand.FullScreen, Alt, "Enter", "Enter"),
        new(WindowCommand.Sidebar, Alt, "B", "KeyB"),
        new(WindowCommand.Paste, Alt, "V", "KeyV"),
        // Each with the modifiers of the drag that selects so (client specification 6.5).
        new(WindowCommand.Copy, Alt, "C", "KeyC"),
        new(WindowCommand.CopyColumns, Alt | Keyboard.HostModifiers.Control, "C", "KeyC"),
        new(WindowCommand.CopyGraphicsText, Alt | Keyboard.HostModifiers.Shift, "C", "KeyC"),
        new(WindowCommand.SelectText, Alt, "T", "KeyT"),
        new(WindowCommand.SwitchMapping, Alt, "K", "KeyK"),
        new(WindowCommand.StorageMode, Alt, "Number1", "Digit1"),
        new(WindowCommand.MemoryMode, Alt, "Number2", "Digit2"),
        new(WindowCommand.PeripheralsMode, Alt, "Number3", "Digit3"),
        new(WindowCommand.VideoMode, Alt, "Number4", "Digit4"),
        new(WindowCommand.SoundMode, Alt, "Number5", "Digit5"),
        new(WindowCommand.KeyboardMode, Alt, "Number6", "Digit6"),
        new(WindowCommand.ProcessorMode, Alt, "Number7", "Digit7"),
        new(WindowCommand.NetworkMode, Alt, "Number8", "Digit8"),
    ];

    /// <summary>
    /// The Alt chords Windows takes before or from any window: "Keyboard
    /// shortcuts in Windows", support.microsoft.com, general shortcuts.
    /// </summary>
    public static readonly IReadOnlySet<string> TakenByWindows =
        new HashSet<string> { "Alt+Tab", "Alt+Esc", "Alt+F4", "Alt+F8", "Alt+Space", "Alt+PrintScreen", "Alt+Shift+Tab", "Alt+Shift+Esc" };

    public static WindowShortcut For(WindowCommand command) => All.Single(s => s.Command == command);

    public static WindowShortcut For(SidebarMode mode) => For(WindowCommand.StorageMode + (int)mode);

    /// <summary>The sidebar mode a command shows, if that is what it does.</summary>
    public static SidebarMode? SidebarModeOf(WindowCommand command) =>
        command is >= WindowCommand.StorageMode and <= WindowCommand.NetworkMode ? (SidebarMode)(command - WindowCommand.StorageMode) : null;

    public static WindowCommand? Match(Keyboard.HostModifiers held, string key) =>
        All.FirstOrDefault(s => s.Modifiers == held && s.Key == key)?.Command;
}
