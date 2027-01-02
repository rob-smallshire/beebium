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
using Beebium.Client.Machines;
using Beebium.Client.Servers;
using Beebium.Client.Storage;

namespace Beebium.Client.Presets;

// The protocol has a message of the same name.
using BlankHardDisc = Beebium.Client.Servers.BlankHardDisc;

/// <summary>
/// A machine being made from a preset (client specification 5.2): the draft,
/// what the server says of it as it is edited, and what it can be given. The
/// server is asked through its commands, no machine being there yet. On the
/// UI thread.
/// </summary>
/// <param name="draftsDirpath">Where a draft is written for the server to read.</param>
/// <param name="pause">How long edits are gathered before the server is asked.</param>
public sealed class MachineConfiguration(ServerLocation servers, RunCommand run, string draftsDirpath, TimeSpan pause)
{
    private const string NvramKey = "nvram";
    private const int SlotCount = 16;
    private readonly Dictionary<string, Task<RomDescription?>> _descriptions = [];
    private string _executable = "";
    private int _edits;
    // The extensions that the seed is for.
    private string? _seeded;
    private Task<IReadOnlyList<BlankHardDisc>>? _blankHardDiscs;
    private Task<IReadOnlyList<string>>? _serialPorts;

    /// <summary>The server's verdict, or the ROMs it offers, changed.</summary>
    public event Action? Changed;

    /// <summary>The server's ROMs to go with a newly chosen MOS were put in the draft.</summary>
    public event Action? Rederived;

    public PresetListing? Preset { get; private set; }
    /// <summary>Null until loaded, and for a preset the server cannot read.</summary>
    public MachineDraft? Draft { get; private set; }
    public PresetSchema? Schema { get; private set; }
    /// <summary>What the non-volatile memory of the machine holds when new, by option. Empty for a machine with none.</summary>
    public JsonObject NvramSeed { get; private set; } = [];
    public IReadOnlyList<PresetDiagnostic> Diagnostics { get; private set; } = [];
    /// <summary>The library's, with the server's verdict on each for the draft, or for the last it could list them for.</summary>
    public IReadOnlyList<LibraryRom> LibraryRoms { get; private set; } = [];
    /// <summary>Whether that is the draft as it was last looked at: the server lists none for one with an error.</summary>
    public bool IsLibraryListed { get; private set; }
    /// <summary>Why there is no verdict, or empty.</summary>
    public string Failure { get; private set; } = "";

    /// <summary>Whether the server has seen the draft as it is and finds no error in it.</summary>
    public bool CanCreate => Draft is not null && IsSettled && Failure.Length == 0 && !Diagnostics.Any(d => d.IsError);

    /// <summary>Whether the verdict is on the draft as it is now.</summary>
    public bool IsSettled { get; private set; }

    public async Task Load(PresetListing preset)
    {
        Preset = preset;
        _executable = servers.ExecutableFor(preset.Model) ?? "";
        var schema = run(_executable, ["describe-preset-schema"]);
        var resolution = await Resolve(PresetCatalogue.IdentityOf(preset));
        var described = await schema;
        Schema = PresetSchema.Parse(described.Output);
        Take(resolution);
        if (Schema is null)
        {
            Failure = described.IsOk ? "The server's description of the machine could not be read." : described.Failure;
        }
        else if (resolution.Resolution is { Preset: { } resolved })
        {
            await LearnSeed(new(resolved));
            var nvram = NvramDraft.Reduce(resolved[NvramKey] as JsonObject, NvramSeed);
            resolved.Remove(NvramKey);
            if (nvram is not null)
            {
                resolved[NvramKey] = nvram;
            }
            Draft = new(resolved);
            Draft.Edited += OnEdited;
            IsSettled = true;
            _ = ListRoms();
        }
        else if (Failure.Length == 0)
        {
            Failure = Diagnostics.FirstOrDefault(d => d.IsError)?.Message ?? "The preset could not be read.";
        }
        Changed?.Invoke();
    }

    /// <summary>Writes the draft as a preset for a machine to be started from, and answers with its file.</summary>
    public string WriteDraft() => Write(Draft!);

    /// <summary>Keeps the draft as a new preset of the user's. The preset it came from is not touched.</summary>
    /// <returns>What went wrong, or null.</returns>
    public async Task<string?> SaveAsPreset(string name)
    {
        var named = Draft!.Copy();
        named.Set("/name", name);
        var filepath = Write(named);
        var result = await run(_executable, ["import-preset", filepath]);
        File.Delete(filepath);
        return result.IsOk ? null : result.Failure;
    }

    /// <summary>What the server makes of a ROM image, asked once for each.</summary>
    public Task<RomDescription?> Describe(string image)
    {
        async Task<RomDescription?> Ask() => await run(_executable, ["describe-rom", image]) is { IsOk: true } result ? RomDescription.Parse(result.Output) : null;
        return _descriptions.TryGetValue(image, out var known) ? known : _descriptions[image] = Ask();
    }

    /// <summary>What the draft has in each of the sixteen slots. A ROM that the server has yet to describe goes by its file's name.</summary>
    public IReadOnlyList<string> SlotNames()
    {
        var roms = new FittedRoms(new(Draft!, Schema!), LibraryRoms);
        return Enumerable.Range(0, SlotCount).Select(slot => roms.NameOf(slot, image =>
            _descriptions.TryGetValue(image, out var asked) && asked is { IsCompletedSuccessfully: true, Result.DisplayTitle: { Length: > 0 } title } ? title : ServerPath.FilenameOf(image))).ToList();
    }

    /// <summary>Has the server describe the images in the slots.</summary>
    /// <returns>Whether any had not been, so that the names may be others now.</returns>
    public async Task<bool> DescribeSlots()
    {
        var sideways = new SidewaysDraft(Draft!, Schema!);
        var images = sideways.Sockets.Select(sideways.Content).Select(c => c.Image).Where(i => i.Length > 0).Distinct();
        var unknown = images.Where(i => !_descriptions.TryGetValue(i, out var asked) || !asked.IsCompleted).ToList();
        await Task.WhenAll(unknown.Select(Describe));
        return unknown.Count > 0;
    }

    /// <summary>
    /// The library's ROMs for a socket. For a full one the verdict is on
    /// replacing what is there. Null when the server cannot list them.
    /// </summary>
    public async Task<IReadOnlyList<LibraryRom>?> LibraryRomsFor(DraftSocket socket)
    {
        if (new SidewaysDraft(Draft!, Schema!).Content(socket).Type == "empty")
        {
            return IsLibraryListed ? LibraryRoms : null;
        }
        var emptied = Draft!.Copy();
        new SidewaysDraft(emptied, Schema!).Set(socket, SocketContent.Empty);
        return await List(emptied);
    }

    /// <summary>The sizes a new hard disc can be, none when the server has none.</summary>
    public Task<IReadOnlyList<BlankHardDisc>> BlankHardDiscs()
    {
        async Task<IReadOnlyList<BlankHardDisc>> Ask() => BlankHardDisc.Parse((await run(_executable, ["--format", "jsonl", "list-blank-hard-discs"])).Output);
        return _blankHardDiscs ??= Ask();
    }

    public Task<IReadOnlyList<string>> SerialPorts()
    {
        async Task<IReadOnlyList<string>> Ask() => SerialPort.Parse((await run(_executable, ["--format", "jsonl", "list-serial-ports"])).Output);
        return _serialPorts ??= Ask();
    }

    /// <summary>Makes a hard disc's pair of files, and answers with the one to choose or with why there is none.</summary>
    public async Task<(string? Filepath, string Failure)> CreateHardDisc(string label, string filepath, bool overwrite)
    {
        var result = await run(_executable, ["create-hard-disc", label, filepath, .. overwrite ? new[] { "--overwrite" } : []]);
        return result.IsOk ? (result.Output.Trim() is { Length: > 0 } created ? created : filepath, "") : (null, result.Failure);
    }

    /// <summary>What the server says of a value that an option of the non-volatile memory does not take.</summary>
    public async Task<string> NvramRefusal(string key, JsonNode? value)
    {
        // Nothing else that may be wrong with the draft is in the way.
        var trial = new MachineDraft(new() { ["model"] = Draft!.Get("/model")?.DeepClone() });
        trial.Set(NvramDraft.PointerTo(key), value);
        var (resolution, failure) = await Resolve(trial);
        return resolution?.Diagnostics.FirstOrDefault(d => d.IsAt(NvramDraft.PointerTo(key)))?.Message
            ?? (failure.Length > 0 ? failure : "The server does not take this value.");
    }

    // The seed can depend on what is fitted, and is what the server makes of
    // the draft with nothing said of the memory.
    private async Task LearnSeed(MachineDraft draft)
    {
        var extensions = draft.Get(ExtensionsDraft.Pointer)?.ToJsonString() ?? "";
        if (extensions == _seeded || NvramSection.From(Schema!) is null)
        {
            return;
        }
        var bare = draft.Copy();
        bare.Set(NvramDraft.Pointer, null);
        if ((await Resolve(bare)).Resolution?.Preset?[NvramKey]?["configure"] is JsonObject seed)
        {
            (_seeded, NvramSeed) = (extensions, seed.DeepClone().AsObject());
        }
    }

    private async void OnEdited()
    {
        var edit = ++_edits;
        IsSettled = false;
        Changed?.Invoke();
        await Task.Delay(pause);
        if (edit != _edits)
        {
            return;
        }
        var answer = await Resolve(Draft!);
        if (edit != _edits)
        {
            return;
        }
        if (answer.Resolution?.Preset is { } resolved)
        {
            // An edit itself, which asks again about the ROMs it brought.
            var isRederived = SidewaysDraft.FollowMos(Draft!, resolved);
            if (isRederived)
            {
                Rederived?.Invoke();
                return;
            }
        }
        await LearnSeed(Draft!);
        if (edit != _edits)
        {
            return;
        }
        Take(answer);
        IsSettled = true;
        Changed?.Invoke();
        await ListRoms();
    }

    private void Take((PresetResolution? Resolution, string Failure) answer)
    {
        Failure = answer.Failure;
        Diagnostics = answer.Resolution?.Diagnostics ?? [];
    }

    private async Task<(PresetResolution? Resolution, string Failure)> Resolve(string preset)
    {
        var result = await run(_executable, ["resolve-preset", preset, "--json"]);
        // It answers whatever its exit code, which only says whether there are errors.
        return PresetResolution.Parse(result.Output) is { } resolution ? (resolution, "")
            : (null, result.IsOk ? "The server's answer could not be read." : result.Failure);
    }

    private async Task<(PresetResolution? Resolution, string Failure)> Resolve(MachineDraft draft)
    {
        var filepath = Write(draft);
        var answer = await Resolve(filepath);
        File.Delete(filepath);
        return answer;
    }

    private async Task ListRoms()
    {
        var edit = _edits;
        var roms = await List(Draft!);
        if (edit == _edits)
        {
            (LibraryRoms, IsLibraryListed) = (roms ?? LibraryRoms, roms is not null);
            Changed?.Invoke();
        }
    }

    private async Task<IReadOnlyList<LibraryRom>?> List(MachineDraft draft)
    {
        var filepath = Write(draft);
        var result = await run(_executable, ["--format", "jsonl", "list-library", "rom", "--preset", filepath]);
        File.Delete(filepath);
        return result.IsOk ? LibraryRom.Parse(result.Output) : null;
    }

    private string Write(MachineDraft draft)
    {
        Directory.CreateDirectory(draftsDirpath);
        var filepath = Path.Combine(draftsDirpath, $"{Guid.NewGuid():N}.json");
        File.WriteAllText(filepath, draft.Serialise());
        return filepath;
    }
}
