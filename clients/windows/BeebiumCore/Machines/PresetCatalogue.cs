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

using System.Security.Cryptography;
using System.Text;
using Beebium.Client.Servers;

namespace Beebium.Client.Machines;

/// <summary>The presets machines are made from, all of it the server's word (client specification 5.1). On the UI thread.</summary>
/// <param name="servers">Null when none are installed.</param>
/// <param name="cacheDirpath">Where thumbnails are kept while the client runs and after.</param>
public sealed class PresetCatalogue(ServerLocation? servers, RunCommand run, string cacheDirpath)
{
    // Any model lists every model's; this one is in every installation.
    private const string ListingModel = "model-b";
    private readonly Dictionary<string, Task<string?>> _thumbnails = [];

    /// <summary>In library order, those whose model is installed.</summary>
    public IReadOnlyList<PresetListing> Presets { get; private set; } = [];
    public bool IsLoaded { get; private set; }

    /// <summary>Why there are none, or empty.</summary>
    public string Failure { get; private set; } = servers?.ExecutableFor(ListingModel) is null
        ? "The Beebium server is not installed on this computer, or could not be found." : "";

    public async Task Load()
    {
        if (servers?.ExecutableFor(ListingModel) is not { } executable)
        {
            return;
        }
        var result = await run(executable, ["list-presets", "--all-models", "--json"]);
        Failure = result.IsOk ? "" : result.Failure;
        Presets = PresetListing.InLibraryOrder(PresetListing.Parse(result.IsOk ? result.Output : "").Where(p => servers.ExecutableFor(p.Model) is not null));
        IsLoaded = true;
    }

    /// <summary>The preset to offer first for a new machine: the one of that id, else the first built in. Null when there are none.</summary>
    public PresetListing? StartingPoint(string lastId) => Presets.FirstOrDefault(p => p.Id == lastId) ?? Presets.FirstOrDefault(p => p.IsBuiltIn) ?? Presets.FirstOrDefault();

    /// <summary>Adds a preset file or archive to the user's own. What it is given is only read.</summary>
    /// <returns>What went wrong, or null; so for each of these.</returns>
    public Task<string?> Import(string filepath) => Manage(ListingModel, "import-preset", filepath);

    /// <summary>Writes a preset as an archive, to keep or to give away.</summary>
    public Task<string?> Export(PresetListing preset, string filepath) => Manage(ListingModel, "export-preset", IdentityOf(preset), "--output", filepath);

    public Task<string?> Delete(PresetListing preset) => Manage(ListingModel, "delete-preset", preset.Id);

    /// <summary>Adds a copy of a preset, under another name, to the user's own.</summary>
    public Task<string?> Duplicate(PresetListing preset, string name) => Manage(preset.Model, "create-preset", "--name", name, "--from", IdentityOf(preset));

    /// <summary>A name for a copy that no preset has.</summary>
    public string NameForCopy(PresetListing preset)
    {
        var stem = System.Text.RegularExpressions.Regex.Replace(preset.Name, @" Copy( \d+)?$", "");
        return Enumerable.Range(1, int.MaxValue).Select(n => n == 1 ? $"{stem} Copy" : $"{stem} Copy {n}").First(name => Presets.All(p => p.Name != name));
    }

    /// <summary>What to call an exported preset: its own file's name, if it has a file.</summary>
    public static string FilenameFor(PresetListing preset) => preset.Filepath.Length > 0 ? Path.GetFileName(preset.Filepath) : $"{preset.Id}.beebium-preset";

    /// <summary>What tells the server which preset is meant.</summary>
    public static string IdentityOf(PresetListing preset) => preset.Filepath.Length > 0 ? preset.Filepath : preset.Id;

    private async Task<string?> Manage(string model, params string[] arguments)
    {
        if (servers?.ExecutableFor(model) is not { } executable)
        {
            return Failure;
        }
        var result = await run(executable, arguments);
        return result.IsOk ? null : result.Failure;
    }

    /// <summary>The file of a preset's picture, or null when it has none.</summary>
    public Task<string?> Thumbnail(PresetListing preset)
    {
        if (!preset.HasThumbnail || servers?.ExecutableFor(preset.Model) is not { } executable)
        {
            return Task.FromResult<string?>(null);
        }
        return _thumbnails.TryGetValue(preset.Filepath + preset.Id, out var known) ? known
            : _thumbnails[preset.Filepath + preset.Id] = Fetch(executable, preset);
    }

    private async Task<string?> Fetch(string executable, PresetListing preset)
    {
        Directory.CreateDirectory(cacheDirpath);
        var filename = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(preset.Filepath + preset.Id)))[..32] + ".png";
        var filepath = Path.Combine(cacheDirpath, filename);
        var result = await run(executable, ["show-preset", preset.Id, "--thumbnail", "--output", filepath]);
        return result.IsOk && File.Exists(filepath) ? filepath : null;
    }
}
