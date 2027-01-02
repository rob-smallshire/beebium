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
using Beebium.Client.Servers;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Presets;

/// <summary>A preset taken from the catalogue to a machine to launch, by the server's commands: client specification 5.2, 5.8 and 5.10.</summary>
public sealed class MachineConfigurationTests : IDisposable
{
    private readonly string _dirpath = Directory.CreateTempSubdirectory("beebium-tests-").FullName;
    private readonly List<string[]> _commands = [];
    private PresetListing _preset = new() { Id = "b", Name = "Model B", Model = "model-b", Filepath = "b.json" };
    // What resolve-preset says of whatever it is given.
    private Func<string, string> _resolve = text => $$"""{"preset": {{text}}, "diagnostics": []}""";
    private string _schema = "describe-preset-schema-model-b.json";
    private TaskCompletionSource? _gate;
    private Action<string> _import = _ => { };

    public void Dispose() => Directory.Delete(_dirpath, recursive: true);

    private async Task<CommandResult> RunCommand(string filepath, IReadOnlyList<string> arguments)
    {
        _commands.Add([.. arguments]);
        var words = arguments.Where(a => a is not ("--format" or "jsonl")).ToArray();
        string TextOf(string path) => File.Exists(path) ? File.ReadAllText(path) : """{"model": "model-b", "speed": 1.0}""";
        switch (words[0])
        {
            case "describe-preset-schema":
                return new(0, File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "schemas", _schema)), "");
            case "resolve-preset":
                var answer = _resolve(TextOf(words[1]));
                await (_gate?.Task ?? Task.CompletedTask);
                return new(answer.Contains("\"error\"", StringComparison.Ordinal) ? 65 : 0, answer, "");
            case "list-library" when _resolve("{}").Contains("\"error\"", StringComparison.Ordinal):
                return new(78, "", "Error: the preset has an error");
            case "list-library":
                var isFull = TextOf(words[^1]).Contains("mine.rom", StringComparison.Ordinal);
                return new(0, $$"""{"id":"view","kind":"rom","socket":"sideways","title":"View","usable":{{(isFull ? "false" : "true")}}}""", "");
            case "describe-rom":
                return new(0, """{"recognised": true, "title": "Mine", "version": "1.0"}""", "");
            case "import-preset":
                _import(words[1]);
                return new(0, "mine", "");
            case "create-hard-disc":
                return words.Contains("--overwrite") ? new(0, words[2] + "\n", "") : new(73, "", "Error: the file exists");
            default:
                return new(0, "", "");
        }
    }

    private async Task<MachineConfiguration> Load()
    {
        File.WriteAllText(Path.Combine(_dirpath, "beebium-model-b.exe"), "");
        File.WriteAllText(Path.Combine(_dirpath, "beebium-server.exe"), "");
        var configuration = new MachineConfiguration(ServerLocation.Find(_dirpath, [])!, RunCommand, Path.Combine(_dirpath, "drafts"), TimeSpan.FromMilliseconds(20));
        await configuration.Load(_preset);
        return configuration;
    }

    [Fact]
    public void An_untouched_preset_can_be_made_at_once_and_is_written_whole() => Run(async () =>
    {
        var configuration = await Load();
        Assert.True(configuration.CanCreate);
        Assert.Equal("BBC Model B", configuration.Schema!.ModelName);
        var filepath = configuration.WriteDraft();
        Schemas.AssertJson("""{"model": "model-b", "speed": 1.0}""", System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(filepath)));
        Assert.StartsWith(Path.Combine(_dirpath, "drafts"), filepath, StringComparison.Ordinal);
    });

    [Fact]
    public void An_edit_waits_for_the_servers_verdict_and_an_error_blocks() => Run(async () =>
    {
        var configuration = await Load();
        _resolve = text => $$"""{"preset": {{text}}, "diagnostics": [{"severity": "error", "path": "/speed", "message": "Too fast"}]}""";
        _commands.Clear();
        configuration.Draft!.Set("/speed", 98);
        configuration.Draft.Set("/speed", 99);
        Assert.False(configuration.CanCreate);
        await Until(() => configuration.Diagnostics.Count == 1, "the diagnostic");
        Assert.False(configuration.CanCreate);
        Assert.Single(_commands, c => c[0] == "resolve-preset");   // the edits were gathered
        Assert.Empty(Directory.GetFiles(Path.Combine(_dirpath, "drafts")));

        _resolve = text => $$"""{"preset": {{text}}, "diagnostics": [{"severity": "warning", "path": "", "message": "Hm"}]}""";
        configuration.Draft.Set("/speed", 2);
        await Until(() => configuration.CanCreate, "the machine to be allowed");
    });

    [Fact]
    public void A_verdict_on_an_earlier_draft_is_ignored() => Run(async () =>
    {
        var configuration = await Load();
        var gate = _gate = new();
        _resolve = text => $$"""{"preset": {{text}}, "diagnostics": [{"severity": "error", "path": "/speed", "message": "Too fast"}]}""";
        configuration.Draft!.Set("/speed", 99);
        await Until(() => _commands.Count(c => c[0] == "resolve-preset") == 2, "the first check");
        _gate = null;
        _resolve = text => $$"""{"preset": {{text}}, "diagnostics": []}""";
        configuration.Draft.Set("/speed", 2);
        await Until(() => configuration.CanCreate, "the second verdict");
        gate.SetResult();
        await Task.Delay(50);
        Assert.True(configuration.CanCreate);
    });

    [Fact]
    public void A_preset_the_server_cannot_read_says_why() => Run(async () =>
    {
        _resolve = _ => """{"preset": null, "diagnostics": [{"severity": "error", "message": "Not a preset"}]}""";
        var configuration = await Load();
        Assert.False(configuration.CanCreate);
        Assert.Null(configuration.Draft);
        Assert.Equal("Not a preset", configuration.Failure);
    });

    [Fact]
    public void The_library_is_listed_for_the_draft_and_for_a_full_socket_as_if_it_were_empty() => Run(async () =>
    {
        var configuration = await Load();
        await Until(() => configuration.LibraryRoms.Count == 1, "the listing");
        Assert.True(configuration.LibraryRoms[0].Usable);
        var sideways = new SidewaysDraft(configuration.Draft!, configuration.Schema!);
        sideways.Set(sideways.Sockets[0], new("rom", "mine.rom"));
        await Until(() => !configuration.LibraryRoms[0].Usable, "the draft's own listing");
        Assert.True((await configuration.LibraryRomsFor(sideways.Sockets[0]))![0].Usable);
        Assert.Equal("mine.rom", sideways.Content(sideways.Sockets[0]).Image);
        Assert.Equal("Mine 1.0", (await configuration.Describe("mine.rom"))!.DisplayTitle);
        await configuration.Describe("mine.rom");
        Assert.Single(_commands, c => c[0] == "describe-rom");
    });

    [Fact]
    public void A_blank_hard_disc_is_made_where_asked_or_says_why_not() => Run(async () =>
    {
        var configuration = await Load();
        var refused = await configuration.CreateHardDisc("20 MB", "data.dat", overwrite: false);
        Assert.Equal((null, "The file exists."), (refused.Filepath, refused.Failure));
        Assert.Equal(("data.dat", ""), await configuration.CreateHardDisc("20 MB", "data.dat", overwrite: true));
    });

    [Fact]
    public void The_library_is_not_empty_only_because_the_draft_is_wrong() => Run(async () =>
    {
        var configuration = await Load();
        await Until(() => configuration.IsLibraryListed, "the listing");
        _resolve = text => $$"""{"preset": {{text}}, "diagnostics": [{"severity": "error", "message": "no"}]}""";
        configuration.Draft!.Set("/speed", -1);
        await Until(() => !configuration.IsLibraryListed, "the refusal");
        Assert.Single(configuration.LibraryRoms);
        Assert.Null(await configuration.LibraryRomsFor(new SidewaysDraft(configuration.Draft, configuration.Schema!).Sockets[^1]));
    });

    [Fact]
    public void A_draft_is_kept_as_a_new_preset_under_its_own_name() => Run(async () =>
    {
        var configuration = await Load();
        var kept = "";
        _import = filepath => kept = File.ReadAllText(filepath);
        Assert.Null(await configuration.SaveAsPreset("Mine"));
        Schemas.AssertJson("""{"model": "model-b", "speed": 1.0, "name": "Mine"}""", System.Text.Json.Nodes.JsonNode.Parse(kept));
        Assert.Equal("", configuration.Draft!.Text("/name"));
        Assert.Empty(Directory.GetFiles(Path.Combine(_dirpath, "drafts")));
    });

    // As the server does: every option filled in over a seed that has the Tube on when a coprocessor is fitted.
    private async Task<MachineConfiguration> LoadIntegraB(string preset)
    {
        _schema = "model-b-integra-b.json";
        _preset = _preset with { Filepath = Path.Combine(_dirpath, "preset.json") };
        File.WriteAllText(_preset.Filepath, preset);
        _resolve = text =>
        {
            var document = JsonNode.Parse(text)!.AsObject();
            var configure = new JsonObject { ["tube"] = document["extensions"] is JsonArray { Count: > 0 }, ["mode"] = 7, ["boot"] = false };
            var diagnostics = new JsonArray();
            foreach (var (key, value) in document["nvram"]?["configure"]?.AsObject() ?? [])
            {
                if (key == "mode" && value!.ToJsonString() == "9")
                {
                    diagnostics.Add(JsonNode.Parse("""{"severity": "error", "path": "/nvram/configure/mode", "message": "'mode' must be a number from 0 to 7 or from 128 to 135."}"""));
                    continue;
                }
                configure[key] = value!.DeepClone();
            }
            document["nvram"] = new JsonObject { ["configure"] = configure, ["bytes"] = document["nvram"]?["bytes"]?.DeepClone() ?? new JsonObject() };
            return new JsonObject { ["preset"] = document, ["diagnostics"] = diagnostics }.ToJsonString();
        };
        return await Load();
    }

    [Fact]
    public void Of_the_resolved_nvram_only_what_is_not_the_seed_is_kept() => Run(async () =>
    {
        var plain = await LoadIntegraB("""{"model": "model-b-integra-b"}""");
        Assert.Null(plain.Draft!.Get("/nvram"));
        Assert.False(plain.Draft.IsChanged(""));
        Schemas.AssertJson("""{"tube": false, "mode": 7, "boot": false}""", plain.NvramSeed);

        var own = await LoadIntegraB("""{"model": "model-b-integra-b", "nvram": {"configure": {"boot": true, "mode": 7}, "bytes": {"126": 255}}}""");
        Schemas.AssertJson("""{"configure": {"boot": true}, "bytes": {"126": 255}}""", own.Draft!.Get("/nvram"));
        Assert.False(own.Draft.IsChanged(""));
    });

    [Fact]
    public void The_seed_is_learned_again_when_the_extensions_change_and_only_then() => Run(async () =>
    {
        var configuration = await LoadIntegraB("""{"model": "model-b-integra-b"}""");
        bool IsTubeOn() => configuration.NvramSeed["tube"]!.GetValue<bool>();
        configuration.Draft!.Set("/extensions", JsonNode.Parse("""[{"name": "acorn-65c02-coprocessor"}]"""));
        await Until(() => configuration.IsSettled, "the verdict");
        Assert.True(IsTubeOn());
        Assert.Null(configuration.Draft.Get("/nvram"));

        _commands.Clear();
        configuration.Draft.Set("/speed", 2);
        await Until(() => configuration.IsSettled, "the next verdict");
        Assert.Single(_commands, c => c[0] == "resolve-preset");

        configuration.Draft.Set("/extensions", null);
        await Until(() => configuration.IsSettled, "the last verdict");
        Assert.False(IsTubeOn());
    });

    [Fact]
    public void A_slot_is_named_by_what_the_draft_puts_in_it() => Run(async () =>
    {
        var configuration = await LoadIntegraB("""
            {"model": "model-b-integra-b", "sideways_bank": {"slots": [
                {"slot": 3, "type": "rom", "image_uri": "roms/basic.rom"}, {"slot": 5, "type": "ram", "image_uri": null}, {"slot": 6, "type": "ram", "image_uri": "roms/loaded.rom"},
                {"slot": 8, "type": "rom", "image_uri": null}, {"slot": 15, "type": "rom", "image_uri": "view"}]}}
            """);
        await Until(() => configuration.LibraryRoms.Count == 1, "the listing");
        string[] Names() => [.. new[] { 0, 3, 5, 6, 8, 15 }.Select(s => configuration.SlotNames()[s])];
        Assert.Equal(16, configuration.SlotNames().Count);
        // The file's name until the server has read the ROM.
        Assert.Equal(["Empty", "basic.rom", "Sideways RAM", "loaded.rom", "ROM (no image)", "View"], Names());
        Assert.True(await configuration.DescribeSlots());
        Assert.Equal(["Empty", "Mine 1.0", "Sideways RAM", "Mine 1.0", "ROM (no image)", "View"], Names());
        Assert.False(await configuration.DescribeSlots());

        var sideways = new SidewaysDraft(configuration.Draft!, configuration.Schema!);
        sideways.Set(sideways.Sockets.Single(s => s.Slots.Contains(3)), SocketContent.Empty);
        Assert.Equal("Empty", Names()[1]);
    });

    [Fact]
    public void Why_a_value_is_refused_is_the_servers_to_say_and_leaves_the_draft_alone() => Run(async () =>
    {
        var configuration = await LoadIntegraB("""{"model": "model-b-integra-b"}""");
        Assert.Equal("'mode' must be a number from 0 to 7 or from 128 to 135.", await configuration.NvramRefusal("mode", 9));
        Assert.Null(configuration.Draft!.Get("/nvram"));
        Assert.True(configuration.CanCreate);
        Assert.Empty(Directory.GetFiles(Path.Combine(_dirpath, "drafts")));
    });
}
