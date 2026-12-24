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

namespace Beebium.Client.Connection;

/// <summary>
/// Streams a part of a window follows only while it is shown: started when
/// both the part is shown and the machine connected, ended with either.
/// </summary>
public sealed class ShownWatch
{
    private readonly MachineSession _session;
    private readonly Func<SessionLink, Task> _follow;
    private CancellationTokenSource? _shown;
    private bool _isShown;

    /// <param name="follow">Given a link that ends with the watch.</param>
    public ShownWatch(MachineSession session, Func<SessionLink, Task> follow)
    {
        (_session, _follow) = (session, follow);
        session.Connected += Restart;
    }

    public bool IsShown
    {
        get => _isShown;
        set
        {
            if (value != _isShown)
            {
                _isShown = value;
                Restart();
            }
        }
    }

    private void Restart()
    {
        _shown?.Cancel();
        _shown = null;
        if (_isShown && _session.Link is { } link)
        {
            _shown = CancellationTokenSource.CreateLinkedTokenSource(link.Ended);
            _ = _follow(link with { Ended = _shown.Token });
        }
    }
}
