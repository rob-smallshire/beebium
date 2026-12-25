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
using Beebium.Client.Connection;
using Beebium.Client.Discovery;
using Beebium.Client.Keyboard;

namespace Beebium.Tests.Application;

public sealed class ApplicationTests : IDisposable
{
    private readonly string _dirpath = Directory.CreateTempSubdirectory("beebium-tests-").FullName;
    private readonly List<string> _log = [];

    public void Dispose() => Directory.Delete(_dirpath, recursive: true);

    private static UserDirectories Directories(string? overridden) =>
        new(name => name == "BEEBIUM_USER_DIRPATH" ? overridden : null, "roaming", "local");

    [Fact]
    public void The_client_has_a_tree_of_its_own()
    {
        var directories = Directories(null);
        Assert.Equal(Path.Combine("roaming", "Beebium", "clients", "gui", "settings.json"), directories.SettingsFilepath);
        Assert.Equal(Path.Combine("roaming", "Beebium", "clients", "gui", "keyboard-mappings"), directories.KeyboardMappingsDirpath);
        Assert.Equal(Path.Combine("local", "Beebium", "clients", "gui", "logs"), directories.LogsDirpath);
    }

    [Fact]
    public void BEEBIUM_USER_DIRPATH_replaces_the_root()
    {
        var directories = Directories("elsewhere");
        Assert.Equal(Path.Combine("elsewhere", "clients", "gui"), directories.ConfigDirpath);
        Assert.Equal(Path.Combine("elsewhere", "clients", "gui", "logs"), directories.LogsDirpath);
        Assert.StartsWith("roaming", Directories("").ConfigDirpath, StringComparison.Ordinal);
    }

    [Fact]
    public void The_oldest_logs_are_pruned_and_nothing_else()
    {
        foreach (var name in new[] { "beebium-20200101-000000-000-1.log", "beebium-20200102-000000-000-1.log", "notes.txt" })
        {
            File.WriteAllText(Path.Combine(_dirpath, name), "");
        }
        using var log = new ClientLog(_dirpath, TimeProvider.System, keep: 2);
        log.Write("a line");
        Assert.Equal(["beebium-20200102-000000-000-1.log", Path.GetFileName(log.Filepath), "notes.txt"],
            Directory.GetFiles(_dirpath).Select(Path.GetFileName).Order(StringComparer.Ordinal));
    }

    [Fact]
    public void Settings_are_remembered()
    {
        var filepath = Path.Combine(_dirpath, "new", "settings.json");
        Assert.Empty(ClientSettings.Load(filepath, _log.Add).Recents);
        (new ClientSettings { KeyboardMappingId = "mine" }).WithRecent(new Endpoint("a")).WithRecent(new Endpoint("b", 1)).Save(filepath);
        var settings = ClientSettings.Load(filepath, _log.Add);
        Assert.Equal([new Endpoint("b", 1), new Endpoint("a")], settings.Recents);
        Assert.Equal("mine", settings.KeyboardMappingId);
        Assert.DoesNotContain("\"recents\"", File.ReadAllText(filepath), StringComparison.Ordinal);
        Assert.Empty(_log);
    }

    [Fact]
    public void Settings_that_do_not_read_are_the_defaults_and_logged()
    {
        var filepath = Path.Combine(_dirpath, "settings.json");
        File.WriteAllText(filepath, "{");
        Assert.Equal(BuiltInMappings.Logical.Id, ClientSettings.Load(filepath, _log.Add).KeyboardMappingId);
        Assert.Single(_log);
    }

    [Fact]
    public void User_mappings_follow_the_built_ins_and_bad_files_are_logged()
    {
        File.WriteAllText(Path.Combine(_dirpath, "a.json"), """{ "version": 2, "id": "mine", "name": "Mine", "keys": [] }""");
        File.WriteAllText(Path.Combine(_dirpath, "b.json"), """{ "version": 2, "id": "mine", "name": "Again", "keys": [] }""");
        File.WriteAllText(Path.Combine(_dirpath, "c.json"), "{}");
        File.WriteAllText(Path.Combine(_dirpath, "d.json"), "{\n nonsense");
        Assert.Equal([.. BuiltInMappings.Names, "Mine"], MappingCatalogue.Load(_dirpath, _log.Add).Select(m => m.Name));
        Assert.Equal(
            [
                "The keyboard mapping in b.json is not used: another mapping has the id mine.",
                "The keyboard mapping in c.json is not used: no version.",
                "The keyboard mapping in d.json is not used: not JSON, at line 2.",
            ],
            _log);
    }

    [Fact]
    public void Every_shortcut_carries_Alt_or_Win_and_none_is_shared_or_Windows_own()
    {
        Assert.All(WindowShortcuts.All, s => Assert.NotEqual(HostModifiers.None, s.Modifiers & (HostModifiers.Alt | HostModifiers.Meta)));
        Assert.Equal(WindowShortcuts.All.Count, WindowShortcuts.All.Select(s => s.Text).Distinct().Count());
        Assert.Empty(WindowShortcuts.All.Select(s => s.Text).Intersect(WindowShortcuts.TakenByWindows));
        Assert.Equal(Enum.GetValues<WindowCommand>(), WindowShortcuts.All.Select(s => s.Command).Distinct().Order());
    }

    [Fact]
    public void No_shortcut_is_on_a_key_a_built_in_mapping_binds_with_Alt_or_Win()
    {
        var bound = BuiltInMappings.All.SelectMany(m => m.Keys)
            .Where(k => (k.With & (HostModifiers.Alt | HostModifiers.Meta)) != 0).Select(k => k.Code).ToHashSet();
        Assert.Contains("F12", bound);
        Assert.DoesNotContain(WindowShortcuts.All, s => bound.Contains(s.Code));
    }

    [Fact]
    public void A_shortcut_matches_its_modifiers_exactly()
    {
        Assert.Equal(WindowCommand.CloseWindow, WindowShortcuts.Match(HostModifiers.Alt, "W"));
        Assert.Null(WindowShortcuts.Match(HostModifiers.Alt | HostModifiers.Control, "W"));   // AltGr+W
        Assert.Null(WindowShortcuts.Match(HostModifiers.None, "W"));
    }

    [Fact]
    public void Alt_and_a_digit_is_the_sidebar_mode_in_that_place()
    {
        Assert.All(Enum.GetValues<SidebarMode>(), mode => Assert.Equal(mode, WindowShortcuts.SidebarModeOf(WindowShortcuts.Match(HostModifiers.Alt, $"Number{(int)mode + 1}")!.Value)));
        Assert.Null(WindowShortcuts.SidebarModeOf(WindowCommand.SwitchMapping));
        Assert.Equal("Alt+4", WindowShortcuts.For(SidebarMode.Video).Text);
    }

    [Fact]
    public void A_repeated_announcement_is_told_from_a_changed_one()
    {
        static DiscoveredMachine Machine(ushort port, string uuid) =>
            new("key", "name", new Endpoint("host", port), false, new Dictionary<string, string> { ["uuid"] = uuid });
        Assert.True(Machine(1, "a").IsSameAs(Machine(1, "a")));
        Assert.False(Machine(1, "a").IsSameAs(Machine(2, "a")));
        Assert.False(Machine(1, "a").IsSameAs(Machine(1, "b")));
    }

    [Fact]
    public void This_hosts_machines_are_listed_first_then_by_name()
    {
        static DiscoveredMachine Machine(string name, bool isHere) =>
            new(name, name, new Endpoint(name), isHere, new Dictionary<string, string>());
        var machines = new List<DiscoveredMachine> { Machine("alpha", false), Machine("Gamma", true), Machine("beta", true) };
        machines.Sort(DiscoveredMachine.Compare);
        Assert.Equal(["beta", "Gamma", "alpha"], machines.Select(m => m.Name));
    }
}
