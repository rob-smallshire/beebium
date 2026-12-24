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

using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.System;

namespace Beebium;

/// <summary>
/// A text field whose edit is the user's until it is done: Return or going
/// elsewhere commits it, Escape puts it back (client specification 12.2).
/// </summary>
internal sealed partial class CommitBox : TextBox
{
    private string _value = "";

    public CommitBox()
    {
        IsSpellCheckEnabled = false;
        AllowFocusOnInteraction = true;
        LostFocus += (_, _) => Commit();
        KeyDown += (_, e) =>
        {
            if (e.Key == VirtualKey.Enter)
            {
                e.Handled = true;
                Commit();
            }
            else if (e.Key == VirtualKey.Escape && Text != _value)
            {
                e.Handled = true;
                Text = _value;
            }
        };
    }

    public event Action<string>? Committed;

    /// <summary>Shows a value, except over an edit under way.</summary>
    public void Show(string value)
    {
        if (FocusState == FocusState.Unfocused || Text == _value)
        {
            Text = value;
        }
        _value = value;
    }

    /// <summary>Commits the edit in the field that has the focus, for an action about to be run with what was typed.</summary>
    public static void CommitFocused(XamlRoot root) => (FocusManager.GetFocusedElement(root) as CommitBox)?.Commit();

    private void Commit()
    {
        if (Text != _value)
        {
            _value = Text;
            Committed?.Invoke(Text);
        }
    }
}
