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

using System.Text.Json.Nodes;
using Beebium.Client.Presets;

namespace Beebium.Tests.Presets;

/// <summary>The server's own schemas, and drafts to edit against them.</summary>
internal static class Schemas
{
    public static PresetSchema ModelB { get; } = Load("describe-preset-schema-model-b");
    public static PresetSchema Master128 { get; } = Load("describe-preset-schema-master-128");
    /// <summary>Those with the nvram section, which have no extensions.</summary>
    public static PresetSchema Master128Nvram { get; } = Load("master-128");
    public static PresetSchema IntegraB { get; } = Load("model-b-integra-b");

    public static MachineDraft Draft(string json) => new(JsonNode.Parse(json)!.AsObject());

    public static MachineDraft WithExtensions(string extensions, string model = "model-b") =>
        Draft($$"""{"model": "{{model}}", "extensions": {{extensions}}}""");

    public static void AssertJson(string expected, JsonNode? actual) =>
        Assert.Equal(JsonNode.Parse(expected)?.ToJsonString(), actual?.ToJsonString());

    private static PresetSchema Load(string name) =>
        PresetSchema.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "schemas", $"{name}.json")))!;
}
