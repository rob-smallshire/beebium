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

/// <summary>The settings and their file. Used from the UI thread.</summary>
public sealed class SettingsStore(string filepath, Action<string> log)
{
    private static readonly TimeSpan Soon = TimeSpan.FromMilliseconds(500);
    private bool _isUnsaved, _isSaveDue;

    public ClientSettings Current { get; private set; } = ClientSettings.Load(filepath, log);

    public void Update(Func<ClientSettings, ClientSettings> change)
    {
        Current = change(Current);
        _isUnsaved = true;
        Flush();
    }

    /// <summary>The same for what changes many times a second, a slider: saved when it has settled a little.</summary>
    public void UpdateOften(Func<ClientSettings, ClientSettings> change)
    {
        Current = change(Current);
        _isUnsaved = true;
        if (!_isSaveDue)
        {
            _ = SaveSoon();
        }
    }

    /// <summary>Saves what has yet to be saved.</summary>
    public void Flush()
    {
        if (!_isUnsaved)
        {
            return;
        }
        _isUnsaved = false;
        try
        {
            Current.Save(filepath);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            log($"settings not saved: {e.Message}");
        }
    }

    private async Task SaveSoon()
    {
        _isSaveDue = true;
        await Task.Delay(Soon);
        _isSaveDue = false;
        Flush();
    }
}
