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
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Beebium;

/// <summary>
/// The keyboard mappings, and the keys the one in use says something of,
/// each a way to press that key with the mouse (client specification 7.4).
/// The mappings are at the top and the keys at the foot.
/// </summary>
internal sealed partial class KeyboardView : Grid, ISidebarMode
{
    private readonly KeyboardInput _keyboard;
    private readonly Action<string, bool, bool> _tap;
    private readonly StackPanel _mappings = new(), _problems = new(), _rows = new(), _switches = new();
    private readonly TextBlock _keysHeading = Controls.Heading("Keys");
    private readonly CheckBox _capsLock = new() { Content = "Synchronise Caps Lock" };
    private BbcKeyTable _table = BbcKeyTable.Empty;

    /// <param name="tap">Presses a BBC key, with SHIFT or CTRL or neither.</param>
    public KeyboardView(KeyboardInput keyboard, Action<string, bool, bool> tap)
    {
        (_keyboard, _tap) = (keyboard, tap);
        Padding = new Thickness(12);
        RowSpacing = 8;
        RowDefinitions.Add(new RowDefinition());
        RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        ToolTipService.SetToolTip(_capsLock, "Keeps the machine's Caps Lock as this computer's is.");
        _capsLock.Click += (_, _) => Change(_keyboard.Mapping with { SynchronizeCapsLock = _capsLock.IsChecked == true });
        var keys = new StackPanel { Spacing = 8, Children = { Controls.Divider(), _keysHeading, _rows, _switches, _capsLock } };
        SetRow(keys, 1);
        Children.Add(new StackPanel { Spacing = 8, Children = { Controls.Heading("Mapping"), _mappings, _problems } });
        Children.Add(keys);
        Update();
    }

    public bool IsShown
    {
        set
        {
            if (value)
            {
                App.Current.LoadMappings();
                Update();
            }
        }
    }

    /// <summary>The keys the connected machine has.</summary>
    public void Use(BbcKeyTable table)
    {
        _table = table;
        Update();
    }

    public void Update()
    {
        var mapping = _keyboard.Mapping;
        _mappings.Children.Clear();
        foreach (var offered in App.Current.Mappings)
        {
            var choice = new RadioButton { Content = offered.Name, GroupName = "KeyboardMapping", IsChecked = offered.Id == mapping.Id };
            choice.Click += (_, _) => App.Current.UseMapping(offered);
            _mappings.Children.Add(choice);
        }
        _problems.Children.Clear();
        foreach (var problem in App.Current.MappingProblems)
        {
            _problems.Children.Add(Controls.Note(problem));
        }
        _rows.Children.Clear();
        foreach (var key in KeyRow.For(mapping, _table))
        {
            _rows.Children.Add(Row(key));
        }
        _keysHeading.ShowIf(_rows.Children.Count > 0);
        _switches.Children.Clear();
        foreach (var (key, isOff) in mapping.Switches)
        {
            var box = new CheckBox { Content = $"Disable {key}", IsChecked = isOff };
            box.Click += (_, _) => Change(_keyboard.Mapping.WithKeySwitchedOff(key, box.IsChecked == true));
            _switches.Children.Add(box);
        }
        _capsLock.IsChecked = mapping.SynchronizeCapsLock;
    }

    // This window's, until a mapping is next chosen.
    private void Change(MappingFile mapping)
    {
        _keyboard.SetMapping(mapping);
        Update();
    }

    private UiButton Row(KeyRow key)
    {
        var row = new UiButton
        {
            Content = Controls.Columns(8, (new TextBlock { Text = key.HostKey }, true), (Controls.Caption(key.Action), false)),
            HorizontalAlignment = HorizontalAlignment.Stretch,
            HorizontalContentAlignment = HorizontalAlignment.Stretch,
            Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent),
            BorderThickness = new Thickness(0),
            Padding = new Thickness(6, 4, 6, 4),
            IsTabStop = false,
        };
        AutomationProperties.SetName(row, $"{key.HostKey}: {key.Action}");
        ToolTipService.SetToolTip(row, "Click to press it on the machine, with Shift or Ctrl held if it is to have them.");
        row.Click += (_, _) =>
        {
            var held = CommandMenus.HeldNow();
            _tap(key.BbcKey, key.BbcShift || held.HasFlag(HostModifiers.Shift), key.BbcCtrl || held.HasFlag(HostModifiers.Control));
        };
        return row;
    }
}
