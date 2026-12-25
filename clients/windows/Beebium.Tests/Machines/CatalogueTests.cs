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

using Beebium.Client.Application;
using Beebium.Client.Machines;
using Beebium.Client.Servers;
using Beebium.Tests.Support;
using static Beebium.Tests.Support.UiThread;

namespace Beebium.Tests.Machines;

/// <summary>The preset catalogue and the saved machines, from an installation whose commands are canned.</summary>
public sealed class CatalogueTests : IDisposable
{
    private readonly string _dirpath = Directory.CreateTempSubdirectory("beebium-tests-").FullName;
    private readonly List<string> _commands = [];
    private Func<IReadOnlyList<string>, CommandResult> _answer = _ => new(0, "", "");

    public void Dispose() => Directory.Delete(_dirpath, recursive: true);

    private ServerLocation Servers(params string[] models)
    {
        foreach (var name in models.Append("server"))
        {
            File.WriteAllText(Path.Combine(_dirpath, $"beebium-{name}.exe"), "");
        }
        return ServerLocation.Find(_dirpath, [])!;
    }

    private Task<CommandResult> RunCommand(string filepath, IReadOnlyList<string> arguments)
    {
        _commands.Add($"{Path.GetFileNameWithoutExtension(filepath)} {string.Join(' ', arguments)}");
        return Task.FromResult(_answer(arguments));
    }

    private const string Rows = """
        {"id":"m","name":"Master 128","source":"system","model":"master-128","release_date":"1986","thumbnail":true}
        {"id":"b","name":"Model B","source":"system","model":"model-b","release_date":"1981-12","thumbnail":true}
        {"id":"mine","name":"Mine","source":"user","model":"model-b","thumbnail":false}
        """;

    [Fact]
    public void The_catalogue_omits_a_preset_whose_model_is_not_installed() => Run(async () =>
    {
        _answer = _ => new(0, Rows, "");
        var catalogue = new PresetCatalogue(Servers("model-b"), RunCommand, _dirpath);
        await catalogue.Load();
        Assert.Equal(["b", "mine"], catalogue.Presets.Select(p => p.Id));
        Assert.Equal("beebium-model-b list-presets --all-models --json", Assert.Single(_commands));
        Assert.Equal("", catalogue.Failure);
    });

    [Fact]
    public void A_new_machine_starts_from_the_preset_used_last_or_else_the_first_built_in() => Run(async () =>
    {
        _answer = _ => new(0, Rows, "");
        var catalogue = new PresetCatalogue(Servers("model-b", "master-128"), RunCommand, _dirpath);
        Assert.Null(catalogue.StartingPoint("mine"));
        await catalogue.Load();
        Assert.Equal("mine", catalogue.StartingPoint("mine")!.Id);
        Assert.Equal("b", catalogue.StartingPoint("deleted-since")!.Id);
        Assert.Equal("b", catalogue.StartingPoint("")!.Id);
    });

    [Fact]
    public void A_catalogue_that_cannot_be_read_says_why() => Run(async () =>
    {
        _answer = _ => new(70, "", "Error: no presets directory");
        var catalogue = new PresetCatalogue(Servers("model-b"), RunCommand, _dirpath);
        await catalogue.Load();
        Assert.Empty(catalogue.Presets);
        Assert.Equal("No presets directory.", catalogue.Failure);
        Assert.NotEqual("", new PresetCatalogue(null, RunCommand, _dirpath).Failure);
    });

    [Fact]
    public void A_thumbnail_is_asked_for_once_and_never_for_a_preset_without_one() => Run(async () =>
    {
        _answer = arguments =>
        {
            if (arguments[0] == "show-preset")
            {
                File.WriteAllText(arguments[^1], "picture");
            }
            return new(0, Rows, "");
        };
        var catalogue = new PresetCatalogue(Servers("model-b"), RunCommand, Path.Combine(_dirpath, "cache"));
        await catalogue.Load();
        var filepath = await catalogue.Thumbnail(catalogue.Presets[0]);
        Assert.True(File.Exists(filepath));
        Assert.Equal(filepath, await catalogue.Thumbnail(catalogue.Presets[0]));
        Assert.Null(await catalogue.Thumbnail(catalogue.Presets[1]));
        Assert.Single(_commands, c => c.Contains("show-preset b --thumbnail", StringComparison.Ordinal));
    });

    [Fact]
    public void The_users_presets_are_managed_by_the_server() => Run(async () =>
    {
        _answer = arguments => arguments[0] == "delete-preset" ? new(65, "", "Error: system presets cannot be deleted") : new(0, Rows, "");
        var catalogue = new PresetCatalogue(Servers("model-b"), RunCommand, _dirpath);
        await catalogue.Load();
        _commands.Clear();
        Assert.Null(await catalogue.Import("given.beebium-preset"));
        Assert.Null(await catalogue.Export(catalogue.Presets[1], "out.beebium-preset"));
        Assert.Equal("System presets cannot be deleted.", await catalogue.Delete(catalogue.Presets[0]));
        var (copied, filename) = (catalogue.Presets[1] with { Name = "Mine Copy 2" }, "C-1.beebium-preset");
        Assert.Equal("Mine Copy", catalogue.NameForCopy(copied));
        Assert.Null(await catalogue.Duplicate(copied, "Mine Copy"));
        Assert.Equal(filename, PresetCatalogue.FilenameFor(copied with { Filepath = Path.Combine(_dirpath, filename) }));
        Assert.Equal("mine.beebium-preset", PresetCatalogue.FilenameFor(copied));
        Assert.Equal(["import-preset given.beebium-preset", "export-preset mine --output out.beebium-preset", "delete-preset b", "create-preset --name Mine Copy --from mine"],
            _commands.Select(c => c["beebium-model-b ".Length..]));
    });

    private SettingsStore Settings(params string[] machineDirpaths)
    {
        var settings = new SettingsStore(Path.Combine(_dirpath, "settings.json"), _ => { });
        foreach (var dirpath in machineDirpaths.Reverse())
        {
            settings.Update(s => s.WithMachine(dirpath));
        }
        return settings;
    }

    [Fact]
    public void Saved_machines_are_the_recent_ones_the_server_can_describe() => Run(async () =>
    {
        _answer = arguments => arguments[^1] == "bad" ? new(66, "", "Error: gone")
            : new(0, $$"""{"machine_dirpath":"{{arguments[^1]}}","name":"{{arguments[^1]}}","uuid":"u","model":"model-b"}""", "");
        var settings = Settings("one", "bad", "two");
        var saved = new SavedMachines(Servers("model-b"), RunCommand, settings);
        Assert.True(saved.HasAny);
        await saved.Load();
        Assert.Equal(["one", "two"], saved.Machines.Select(m => m.Name));
        // One on a drive not attached now is not shown, and not forgotten.
        Assert.Equal(["one", "bad", "two"], settings.Current.RecentMachines);

        saved.Forget("ONE");
        Assert.Equal(["two"], saved.Machines.Select(m => m.Name));
        Assert.Equal(["bad", "two"], settings.Current.RecentMachines);
    });

    [Fact]
    public void Machines_of_one_name_are_told_apart_by_their_folders()
    {
        static SavedMachine Of(string folder, string name) => new() { Name = name, MachineDirpath = Path.Combine(folder, name + ".beebium-machine"), Uuid = folder, Model = "model-b" };
        SavedMachine[] machines = [Of("work", "Elite"), Of("home", "elite"), Of("home", "Other")];
        Assert.Equal(["work", "home", ""], machines.Select(m => SavedMachines.TellingFolder(m, machines)));
    }
}
