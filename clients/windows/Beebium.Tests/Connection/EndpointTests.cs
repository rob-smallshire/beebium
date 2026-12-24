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

public sealed class EndpointTests
{
    [Theory]
    [InlineData("localhost:48875", "localhost", 48875)]
    [InlineData("  box.local ", "box.local", 48875)]
    [InlineData("10.0.0.7:65535", "10.0.0.7", 65535)]
    [InlineData("[fe80::1]:49000", "fe80::1", 49000)]
    [InlineData("[::1]", "::1", 48875)]
    [InlineData("::1", "::1", 48875)]
    public void An_address_is_a_host_and_perhaps_a_port(string text, string host, int port) =>
        Assert.Equal(new Endpoint(host, port), Endpoint.Parse(text));

    [Theory]
    [InlineData("")]
    [InlineData("host:")]
    [InlineData("host:0")]
    [InlineData("host:65536")]
    [InlineData("host:+80")]
    [InlineData("two words")]
    [InlineData("http://host")]
    [InlineData("a:b:c")]
    [InlineData("[host]:1")]
    [InlineData("[::1]x")]
    public void Anything_else_is_not_an_address(string text) => Assert.Null(Endpoint.Parse(text));

    [Theory]
    [InlineData("localhost", 1, "localhost:1")]
    [InlineData("::1", 1, "[::1]:1")]
    public void It_is_written_as_it_is_typed(string host, int port, string text) =>
        Assert.Equal(text, new Endpoint(host, port).ToString());

    [Fact]
    public void Recents_have_the_latest_first_and_no_place_twice()
    {
        Endpoint a = new("a"), b = new("b"), c = new("c");
        Assert.Equal([new Endpoint("B"), a], Endpoint.UpdatedRecents([a, b, c], new Endpoint("B"), cap: 2));
    }

    [Theory]
    [InlineData("beebium://connect?host=localhost&port=49000", "localhost", 49000)]
    [InlineData("beebium://connect?host=localhost&run=1", "localhost", 48875)]
    [InlineData("BEEBIUM://connect/?port=1&host=%3A%3A1", "::1", 1)]
    public void A_connect_link_names_a_place(string link, string host, int port) =>
        Assert.Equal(new Endpoint(host, port), ConnectLink.Parse(link));

    [Theory]
    [InlineData("beebium://connect")]
    [InlineData("beebium://connect?host=")]
    [InlineData("beebium://connect?host=a&port=x")]
    [InlineData("beebium://open?host=a")]
    [InlineData("https://connect?host=a")]
    [InlineData("a file.json")]
    public void Any_other_link_is_not_one(string link) => Assert.Null(ConnectLink.Parse(link));
}
