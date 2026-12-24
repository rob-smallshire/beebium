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

namespace Beebium.Tests.Connection;

public sealed class HostIdentityTests
{
    /// <summary>The vectors of tests/test_host_fingerprint.cpp: both ends must agree on the recipe.</summary>
    [Theory]
    [InlineData("0123456789abcdef0123456789abcdef", "15914c4f37b82c1b291e342373d4bf6dc4bec5fbdfb4381ae1ddb818df06b8d0")]
    [InlineData("", "fddd92f8a9271a5a1e6688f13ec6d0aa6d1a6fef9ed442f855b0fe8a8b03eeda")]
    public void The_fingerprint_is_the_servers_recipe(string identifier, string fingerprint) =>
        Assert.Equal(fingerprint, HostIdentity.FingerprintOf(identifier));

    [Theory]
    [InlineData("a", "a", true)]
    [InlineData("a", "b", false)]
    [InlineData("", "a", false)]
    [InlineData("a", "", false)]
    [InlineData("", "", false)]
    public void An_unknown_fingerprint_matches_nothing(string server, string client, bool isSame) =>
        Assert.Equal(isSame, HostIdentity.IsSameHost(server, client));

    [Fact]
    public void Windows_identifies_itself()
    {
        if (OperatingSystem.IsWindows())
        {
            Assert.Equal(64, HostIdentity.Fingerprint().Length);
        }
    }
}
