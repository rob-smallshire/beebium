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

using Beebium.Client.Connection;
using Beebium.Client.Keyboard;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Keyboard;

/// <summary>Paste as typing: client specification 7.5.</summary>
public sealed class SessionTypingTests
{
    private static void With(Func<FakeBeebiumServer, MachineSession, SessionTyping, Task> body) => Run(async () =>
    {
        await using var server = FakeBeebiumServer.Start();
        var session = new MachineSession(FakeBeebiumServer.HostFingerprint, FakeBeebiumServer.Fingerprint, _ => { });
        await session.Connect(server.Endpoint);
        await body(server, session, new SessionTyping(session, _ => { }));
        session.Disconnect();
    });

    [Fact]
    public void A_paste_lasts_until_the_server_has_typed_it() => With(async (server, _, typing) =>
    {
        var paste = typing.Paste("PRINT");
        server.Typing.Writer.TryWrite(new() { PendingCharacters = 3 });
        await Task.Delay(50);
        Assert.True(typing.IsPasting);
        server.Typing.Writer.TryWrite(new() { Idle = true });
        Assert.Null(await paste);
        Assert.False(typing.IsPasting);
    });

    [Fact]
    public void A_cancelled_paste_is_no_failure() => With(async (_, _, typing) =>
    {
        var paste = typing.Paste("PRINT");
        await typing.Cancel();
        Assert.Null(await paste);
    });

    [Fact]
    public void What_was_not_typed_is_told() => With(async (server, session, typing) =>
    {
        Assert.Equal("The BBC has no snowman.", await typing.Paste("\u2603"));
        server.Typing.Writer.TryWrite(new() { Idle = true, DiscardedByReset = 4 });
        Assert.Equal("The machine was reset, so the last 4 characters were not typed.", await typing.Paste("PRINT"));
        var paste = typing.Paste("PRINT");
        await Task.Delay(50);
        session.Disconnect();
        Assert.Contains("lost", await paste, StringComparison.Ordinal);
        Assert.False(typing.IsPasting);
    });
}
