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
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>The cassette deck, the disc controller and its drives, and the hard discs (client specification 5.2, 9.0, 9.3).</summary>
internal sealed partial class StorageSection : SectionView
{
    private const string Controller = "/storage/fdc_socket", Drives = "/storage/floppy_drives", Tape = "/storage/cassette/image_uri";
    private readonly ImageRow? _tape;
    private readonly StackPanel _controllerRow = new() { Spacing = 4 };
    private readonly PickList _controller = new() { Header = "Disc Controller" };
    private readonly TextBlock _controllerNote = Controls.Note();
    private readonly DiagnosticLine _controllerProblems = new();
    private readonly List<ImageRow> _drives = [];
    private readonly HardDiscsView? _hardDiscs;

    public StorageSection(ConfiguratorPage page) : base(page)
    {
        if (Schema.Section("storage")?["cassette"]?["has_cassette"]?.GetValue<bool>() == true)
        {
            _tape = new(this, Schema.Section("storage")!["cassette"]!["label"]?.GetValue<string>() ?? "Cassette", "tape-image", "Tape images", Schema.TapeTypes, image => Draft.Set(Tape, image));
            Children.Add(_tape);
        }
        foreach (var part in new UIElement[] { _controller, _controllerNote, _controllerProblems })
        {
            _controllerRow.Children.Add(part);
        }
        Children.Add(_controllerRow);
        _controller.Picked += index => Draft.Set(Controller, new JsonObject { ["id"] = Schema.DiscControllers[index].Id });
        for (var i = 0; i < Schema.Drives.Count; i++)
        {
            var (index, drive) = (i, Schema.Drives[i]);
            var row = new ImageRow(this, drive.Label.Length > 0 ? drive.Label : $"Floppy drive {i}", "disc-image", "Disc images", drive.ImageTypes, image => SetDisc(index, image));
            _drives.Add(row);
            Children.Add(row);
        }
        if (HardDiscsDraft.For(Draft, Schema) is not null)
        {
            Children.Add(_hardDiscs = new(this));
        }
    }

    public override void Update()
    {
        _tape?.Update(Draft.Text(Tape), Tape);
        var fitted = Draft.Get(Controller) is { } socket ? MachineDraft.TextOf(socket["id"]) : null;
        // A machine with its controller built in has no socket to choose for.
        _controllerRow.ShowIf(Schema.DiscControllers.Count > 0 && fitted is not null);
        var index = Schema.DiscControllers.ToList().FindIndex(c => c.Id == fitted);
        _controller.Show(Schema.DiscControllers.Select(c => c.Label), index);
        _controllerNote.Say(index >= 0 ? Schema.DiscControllers[index].Description : "");
        _controllerProblems.Show(Configuration.Diagnostics.Where(d => d.IsAt(Controller)));
        var discs = Draft.Get(Drives) as JsonArray;
        for (var i = 0; i < _drives.Count; i++)
        {
            _drives[i].ShowIf(fitted != "none" && i < discs?.Count);
            _drives[i].Update(MachineDraft.TextOf(i < discs?.Count ? discs[i]?["image_uri"] : null), $"{Drives}/{i}");
        }
        _hardDiscs?.Update();
    }

    private void SetDisc(int index, string? image)
    {
        var drives = Draft.ArrayAt(Drives);
        if (index < drives.Count)
        {
            drives[index]!["image_uri"] = image;
            Draft.Set(Drives, drives);
        }
    }

    /// <summary>A drive or the deck, and the image to start with in it.</summary>
    private sealed partial class ImageRow : StackPanel
    {
        private readonly StorageSection _section;
        private readonly CommitBox _image = new() { PlaceholderText = "Empty" };
        private readonly UiButton _clear = new() { Content = "Clear", VerticalAlignment = VerticalAlignment.Bottom };
        private readonly DiagnosticLine _problems = new();

        public ImageRow(StorageSection section, string label, string key, string kind, IReadOnlyList<string> types, Action<string?> set)
        {
            _section = section;
            Spacing = 4;
            _image.Header = label;
            var browse = new UiButton { Content = "Browse...", VerticalAlignment = VerticalAlignment.Bottom };
            AutomationProperties.SetName(browse, $"Browse for {label}");
            AutomationProperties.SetName(_clear, $"Clear {label}");
            _image.Committed += text => set(ImageUri.From(text));
            _clear.Click += (_, _) => set(null);
            browse.Click += async (_, _) =>
            {
                if (await section.Page.Choose(new(key, label, _image.Text, PathChooser.OpenFile), kind, types.Select(t => "." + t).ToList()) is { } filepath)
                {
                    set(ImageUri.From(filepath));
                }
            };
            Children.Add(Controls.Columns(8, (_image, true), (browse, false), (_clear, false)));
            Children.Add(_problems);
        }

        public void Update(string uri, string pointer)
        {
            _image.Show(ImageUri.ToPath(uri));
            _clear.IsEnabled = uri.Length > 0;
            _problems.Show(_section.Configuration.Diagnostics.Where(d => d.IsAt(pointer)));
        }
    }

    private sealed partial class HardDiscsView : StackPanel
    {
        private readonly StorageSection _section;
        private readonly List<HardDiscRow> _rows = [];
        private readonly StackPanel _list = new() { Spacing = 10 };
        private readonly TextBlock _nothing = Controls.Note("No hard discs."), _full = Controls.Note();
        private readonly UiButton _add = new() { Content = "Add Disc" };

        public HardDiscsView(StorageSection section)
        {
            _section = section;
            Spacing = 8;
            foreach (var part in new UIElement[] { Controls.Heading("Hard Discs"), _nothing, _list, _add, _full })
            {
                Children.Add(part);
            }
            _add.Click += (_, _) => Discs.Add();
        }

        private HardDiscsDraft Discs => HardDiscsDraft.For(_section.Draft, _section.Schema)!;

        public void Update()
        {
            var discs = Discs;
            var all = discs.All;
            while (_rows.Count < all.Count)
            {
                var row = new HardDiscRow(_section);
                _rows.Add(row);
                _list.Children.Add(row);
            }
            while (_rows.Count > all.Count)
            {
                _rows.RemoveAt(_rows.Count - 1);
                _list.Children.RemoveAt(_rows.Count);
            }
            for (var i = 0; i < all.Count; i++)
            {
                _rows[i].Update(discs, i);
            }
            _nothing.ShowIf(all.Count == 0);
            _add.IsEnabled = discs.CanAdd;
            _full.Say(discs.CanAdd ? "" : $"This machine holds at most {discs.Kind.MostPerAdapter} hard discs.");
        }
    }

    private sealed partial class HardDiscRow : StackPanel
    {
        private readonly StorageSection _section;
        private readonly PickList _id = new() { MinWidth = 80 }, _unit = new() { MinWidth = 80 };
        private readonly CommitBox _image = new() { Header = "Image" };
        private readonly TextBlock _note = Controls.Note();
        private readonly DiagnosticLine _problems = new();
        private int _index, _idMin, _unitMin;

        public HardDiscRow(StorageSection section)
        {
            _section = section;
            Spacing = 6;
            var remove = Controls.IconButton("\uE74D", "Remove this hard disc");
            remove.VerticalAlignment = VerticalAlignment.Bottom;
            var browse = new DropDownButton { Content = "Browse", VerticalAlignment = VerticalAlignment.Bottom };
            var menu = new MenuFlyout();
            browse.Flyout = menu;
            menu.Opening += (_, _) => _ = FillMenu(menu);
            Children.Add(Controls.Columns(8, (_id, false), (_unit, false), (_image, true), (browse, false), (remove, false)));
            Children.Add(_note);
            Children.Add(_problems);
            _id.Picked += index => Discs.SetId(Disc, _idMin + index);
            _unit.Picked += index => Discs.SetUnit(Disc, _unitMin + index);
            _image.Committed += text => Discs.SetImage(Disc, text.Trim());
            remove.Click += (_, _) => Discs.Remove(Disc);
        }

        private HardDiscsDraft Discs => HardDiscsDraft.For(_section.Draft, _section.Schema)!;
        private HardDisc Disc => Discs.All[_index];

        public void Update(HardDiscsDraft discs, int index)
        {
            _index = index;
            var (disc, kind) = (discs.All[index], discs.Kind);
            _idMin = ShowNumbers(_id, kind.Id, disc.Id);
            _unit.ShowIf(kind.Unit is not null);
            if (kind.Unit is { } unit)
            {
                _unitMin = ShowNumbers(_unit, unit, disc.Unit);
                ToolTipService.SetToolTip(_unit, "ADFS sees logical units 0-3 of SCSI ID 0 as drives 0-3");
            }
            _image.Show(disc.Image);
            var where = kind.Unit is null ? $"SCSI ID {disc.Id}" : $"SCSI ID {disc.Id}, logical unit {disc.Unit}";
            _note.Say(discs.IsDuplicate(disc) ? $"Another disc uses {where}."
                : disc.Image.Length > 0 && !Path.IsPathFullyQualified(disc.Image) ? "A per-machine working copy is used." : "");
            _problems.Show(_section.Configuration.Diagnostics.Where(d => d.IsAt($"{ExtensionsDraft.Pointer}/{disc.Index}")));
        }

        private static int ShowNumbers(PickList list, SchemaParameter parameter, int value)
        {
            var (min, max) = ((int)(parameter.Min ?? 0), (int)(parameter.Max ?? 7));
            list.Header = parameter.Label;
            list.Show(Enumerable.Range(min, max - min + 1).Select(n => $"{n}"), value - min);
            return min;
        }

        private async Task FillMenu(MenuFlyout menu)
        {
            menu.Items.Clear();
            menu.Items.Add(CommandMenus.Item("Hard Disc Image...", async () =>
            {
                if (await _section.Page.Choose(new("hard-disc", "Choose a hard disc image", "", PathChooser.OpenFile), "Hard disc images", new[] { ".dat", ".dsc" }) is { } filepath)
                {
                    Discs.SetImage(Disc, filepath);
                }
            }));
            var bundled = _section.Schema.BundledImages("hard-disc", Discs.Kind.Disc);
            if (bundled.Count > 0)
            {
                var library = new MenuFlyoutSubItem { Text = "Library" };
                foreach (var image in bundled)
                {
                    library.Items.Add(CommandMenus.Item(image.DisplayName.Length > 0 ? image.DisplayName : image.Image, () => Discs.SetImage(Disc, image.Image)));
                }
                menu.Items.Add(library);
            }
            var blank = new MenuFlyoutSubItem { Text = "New Blank Hard Disc" };
            menu.Items.Add(blank);
            var clear = CommandMenus.Item("Clear", () => Discs.SetImage(Disc, ""));
            clear.IsEnabled = Disc.Image.Length > 0;
            menu.Items.Add(clear);
            foreach (var size in await _section.Configuration.BlankHardDiscs())
            {
                blank.Items.Add(CommandMenus.Item($"{size.Label}...", () => _ = Create(size.Label)));
            }
            if (blank.Items.Count == 0)
            {
                blank.Items.Add(Controls.Greyed("The server has no blank hard discs"));
            }
        }

        private async Task Create(string label)
        {
            if (await _section.Page.Choose(new("new-hard-disc", $"New blank hard disc, {label}", $"{label}.dat", PathChooser.SaveFile)) is not { } filepath)
            {
                return;
            }
            // The dialog has asked about a file that is there, and may have made an empty one of the name.
            var (created, failure) = await _section.Configuration.CreateHardDisc(label, filepath, File.Exists(filepath));
            if (created is null)
            {
                await MachineDialogs.Tell(XamlRoot, "The hard disc could not be made.", failure);
            }
            else
            {
                Discs.SetImage(Disc, created);
            }
        }
    }
}
