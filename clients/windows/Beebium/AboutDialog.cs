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

using System.Reflection;
using Beebium.Client;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

internal static class AboutDialog
{
    public static string Version { get; } =
        Assembly.GetExecutingAssembly().GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion.Split('+')[0] ?? "";

    public static async Task Show(Window window) => await Dialogs.Show(new ContentDialog
    {
        XamlRoot = window.Content.XamlRoot,
        Title = "Beebium",
        Content = new TextBlock
        {
            Text = $"A BBC Micro emulator.\n\nVersion {Version}\nProtocol {ProtocolFingerprint.Value}\n\n"
                + "Copyright 2026 Robert Smallshire. Free software under the GNU General Public License, version 3 or later.",
            TextWrapping = TextWrapping.Wrap,
            IsTextSelectionEnabled = true,
        },
        CloseButtonText = "Close",
    });
}
