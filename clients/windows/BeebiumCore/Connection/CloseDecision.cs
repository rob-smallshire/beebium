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

public enum CloseAction
{
    /// <summary>The server is left as it is.</summary>
    Disconnect,
    ShutDown,
    /// <summary>Others use it too: the user decides.</summary>
    Ask,
}

/// <summary>What becomes of a server when its window closes (client specification 4.5).</summary>
public static class CloseDecision
{
    /// <param name="isOurs">Whether this client started the server.</param>
    /// <param name="clientCount">Everyone connected to it, this window included.</param>
    /// <param name="isUnlinked">Whether the user has asked for the machine to outlive the window.</param>
    public static CloseAction OnClose(bool isOurs, int clientCount, bool isUnlinked = false) =>
        !isOurs || isUnlinked ? CloseAction.Disconnect : clientCount > 1 ? CloseAction.Ask : CloseAction.ShutDown;

    /// <summary>When the client quits, a server that others use runs on.</summary>
    public static CloseAction OnQuit(bool isOurs, int clientCount, bool isUnlinked = false) =>
        OnClose(isOurs, clientCount, isUnlinked) is CloseAction.ShutDown ? CloseAction.ShutDown : CloseAction.Disconnect;
}
