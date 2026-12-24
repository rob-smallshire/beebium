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

namespace Beebium.Tests.Keyboard;

public sealed class MappingFileTests
{
    private static string File(string keys, string version = "2") =>
        $$"""{ "version": {{version}}, "id": "x", "name": "Mine", "keys": [{{keys}}] }""";

    [Theory]
    [InlineData("nonsense", "not JSON")]
    [InlineData("[]", "not a JSON object")]
    [InlineData("""{ "id": "x" }""", "no version")]
    [InlineData("""{ "version": 1, "keyMappings": [] }""", "version 1: convert it to version 2 first")]
    [InlineData("""{ "version": 3 }""", "version 3 is newer than this client reads")]
    [InlineData("""{ "version": 2, "name": "Mine", "keys": [] }""", "no id")]
    public void A_file_that_is_not_version_2_is_refused_with_the_reason(string json, string reason) =>
        Assert.StartsWith(reason, Assert.Throws<MappingFileException>(() => MappingFile.Parse(json)).Message, StringComparison.Ordinal);

    [Theory]
    [InlineData("""{ "bbc": { "key": "A" } }""", "an entry needs exactly one of code and platform")]
    [InlineData("""{ "code": "KeyA", "with": ["Hyper"], "bbc": { "key": "A" } }""", "unknown host modifier \"Hyper\"")]
    [InlineData("""{ "code": "KeyA", "bbc": {} }""", "an entry needs a bbc object with a key")]
    [InlineData("""{ "platform": "windows", "bbc": { "key": "A" } }""", "a windows platform entry needs a scanCode")]
    [InlineData("""{ "platform": "windows", "scanCode": 30, "bbc": { "key": "A" } }""", "a windows platform entry names scanCode 30, which has the code KeyA")]
    public void A_malformed_entry_is_refused_with_the_reason(string entry, string reason) =>
        Assert.Equal(reason, Assert.Throws<MappingFileException>(() => MappingFile.Parse(File(entry))).Message);

    [Fact]
    public void Entries_for_other_platforms_are_passed_over_unread() =>
        Assert.Empty(MappingFile.Parse(File("""
            { "platform": "macOS", "keyCode": 179, "bbc": { "key": "f0" } },
            { "when": { "platform": "linux" }, "code": 7 }
            """)).Keys);
}
