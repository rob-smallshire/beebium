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

public sealed class MappingSwitchTests
{
    private static readonly MappingFile Logical = BuiltInMappings.Logical, Snapper = BuiltInMappings.All.Single(m => m.Name == "Snapper"),
        Thrust = BuiltInMappings.All.Single(m => m.Name == "Thrust");

    [Fact]
    public void With_another_in_use_it_switches_to_Logical_and_then_back()
    {
        var mappings = new MappingSwitch(Snapper.Id);
        Assert.Equal(Logical, mappings.Target(BuiltInMappings.All));
        mappings.Use(Logical.Id);
        Assert.Equal(Snapper, mappings.Target(BuiltInMappings.All));
        mappings.Use(Thrust.Id);
        mappings.Use(Logical.Id);
        Assert.Equal(Thrust, mappings.Target(BuiltInMappings.All));
    }

    [Fact]
    public void With_Logical_the_only_one_used_there_is_nothing_to_switch_to()
    {
        var mappings = new MappingSwitch(Logical.Id);
        mappings.Use(Logical.Id);
        Assert.Null(mappings.Target(BuiltInMappings.All));
    }

    [Fact]
    public void A_mapping_whose_file_has_gone_is_not_switched_to()
    {
        var mappings = new MappingSwitch("mine");
        mappings.Use(Logical.Id);
        Assert.Null(mappings.Target(BuiltInMappings.All));
    }
}
