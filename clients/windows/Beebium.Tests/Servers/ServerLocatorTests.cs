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

using Beebium.Client.Servers;

namespace Beebium.Tests.Servers;

public sealed class ServerLocatorTests : IDisposable
{
    private readonly string _dirpath = Directory.CreateTempSubdirectory("beebium-tests-").FullName;

    public void Dispose() => Directory.Delete(_dirpath, recursive: true);

    private string Install(string name, params string[] models)
    {
        var bin = Directory.CreateDirectory(Path.Combine(_dirpath, name, "bin")).FullName;
        File.WriteAllText(Path.Combine(bin, "beebium-server.exe"), "");
        foreach (var model in models)
        {
            File.WriteAllText(Path.Combine(bin, $"beebium-{model}.exe"), "");
        }
        return bin;
    }

    [Fact]
    public void The_chosen_folder_wins_over_the_path()
    {
        var chosen = Install("chosen", "model-b");
        var onPath = Install("path", "model-b");
        var found = ServerLocation.Find(chosen, [onPath])!;
        Assert.Equal((chosen, ServerSource.Settings), (found.BinDirpath, found.Source));
    }

    [Fact]
    public void The_server_that_came_with_the_client_is_used_before_the_path_and_after_a_choice()
    {
        var bundled = Install(Path.Combine("app", "server"), "model-b");
        var (chosen, onPath, app) = (Install("chosen", "model-b"), Install("path", "model-b"), Path.Combine(_dirpath, "app"));
        var found = ServerLocation.Find("", [onPath], app)!;
        Assert.Equal((bundled, ServerSource.Bundled), (found.BinDirpath, found.Source));
        Assert.Equal(chosen, ServerLocation.Find(chosen, [onPath], app)!.BinDirpath);
        Assert.Equal(onPath, ServerLocation.Find("", [onPath], Path.Combine(_dirpath, "chosen"))!.BinDirpath);
    }

    [Fact]
    public void The_install_root_may_be_chosen_in_place_of_its_bin()
    {
        var bin = Install("root", "model-b");
        Assert.Equal(bin, ServerLocation.Find(Path.GetDirectoryName(bin), [])!.BinDirpath);
    }

    [Fact]
    public void A_chosen_folder_without_servers_is_reported_not_passed_over()
    {
        var onPath = Install("path", "model-b");
        Assert.Null(ServerLocation.Find(Path.Combine(_dirpath, "nothing"), [onPath]));
    }

    [Fact]
    public void A_scoop_shim_leads_to_the_installation_it_names()
    {
        var bin = Install("app", "model-b");
        var shims = Directory.CreateDirectory(Path.Combine(_dirpath, "shims")).FullName;
        File.WriteAllText(Path.Combine(shims, "beebium-server.exe"), "");
        File.WriteAllText(Path.Combine(shims, "beebium-server.shim"), $"path = \"{Path.Combine(bin, "beebium-server.exe")}\"\r\n");
        var found = ServerLocation.Find(null, ["", Path.Combine(_dirpath, "missing"), shims])!;
        Assert.Equal((bin, ServerSource.Path), (found.BinDirpath, found.Source));
    }

    [Fact]
    public void A_shim_whose_installation_is_gone_finds_nothing()
    {
        File.WriteAllText(Path.Combine(_dirpath, "beebium-server.exe"), "");
        File.WriteAllText(Path.Combine(_dirpath, "beebium-server.shim"), "path = \"" + Path.Combine(_dirpath, "gone", "beebium-server.exe") + "\"");
        Assert.Null(ServerLocation.Find(null, [_dirpath]));
    }

    [Fact]
    public void A_model_has_an_executable_only_where_one_is_installed()
    {
        var servers = ServerLocation.Find(Install("app", "model-b"), [])!;
        Assert.EndsWith("beebium-model-b.exe", servers.ExecutableFor("model-b"), StringComparison.Ordinal);
        Assert.Null(servers.ExecutableFor("master-128"));
        Assert.Null(servers.ExecutableFor(Path.Combine("..", "bin", "model-b")));
    }
}
