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

using Beebium.Client.Presets;
using Beebium.Client.Servers;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;

namespace Beebium;

/// <summary>The MOS ROM, then the sideways sockets in the order the MOS looks at them (client specification 5.8 to 5.10).</summary>
internal sealed partial class MemorySection : SectionView
{
    private static readonly string[] RomExtensions = new[] { ".rom", ".bin" };
    private readonly MosRow _mos;
    private readonly List<SocketRow> _rows = [];

    public MemorySection(ConfiguratorPage page) : base(page)
    {
        _mos = new(this);
        Children.Add(_mos);
        if (Schema.Section("sideways_bank")?["has_aliasing"]?.GetValue<bool>() == true)
        {
            Children.Add(Controls.Note("Each socket on this machine answers several aliased slot numbers."));
        }
    }

    private FittedRoms Fitted => new(new SidewaysDraft(Draft, Schema), Configuration.LibraryRoms);

    public override void Update()
    {
        _mos.Update();
        var sockets = new SidewaysDraft(Draft, Schema).Sockets;
        while (_rows.Count < sockets.Count)
        {
            var row = new SocketRow(this);
            _rows.Add(row);
            Children.Add(row);
        }
        for (var i = 0; i < _rows.Count; i++)
        {
            _rows[i].Update(sockets, i);
        }
    }

    /// <param name="target">A slot of the socket to show.</param>
    public override void Reveal(string target) =>
        _rows.Find(r => r.Socket.Slots.Any(s => s.ToString(System.Globalization.CultureInfo.InvariantCulture) == target))?.StartBringIntoView();

    private async Task<string?> ChooseImage(string key, string label) =>
        await Page.Choose(new(key, $"Choose an image for {label}", "", PathChooser.OpenFile), "ROM images", RomExtensions);

    /// <summary>The library's ROMs for a kind of socket, and a line for those that need more hardware.</summary>
    private MenuFlyoutSubItem LibraryMenu(IReadOnlyList<LibraryRom>? roms, string socket, string nothing, Action<LibraryRom> choose)
    {
        var library = new MenuFlyoutSubItem { Text = "Library" };
        if (roms is null)
        {
            library.Items.Add(Controls.Greyed("The library can be listed once the errors are put right"));
            return library;
        }
        var offered = LibraryRom.Offered(roms, socket);
        for (var i = 0; i < offered.Count; i++)
        {
            var rom = offered[i];
            if (i > 0 && offered[i - 1].IsFromPreset && !rom.IsFromPreset)
            {
                library.Items.Add(new MenuFlyoutSeparator());
            }
            var item = CommandMenus.Item(rom.Title, () => choose(rom));
            ToolTipService.SetToolTip(item, rom.Description.Length > 0 ? rom.Description : null);
            library.Items.Add(item);
        }
        if (offered.Count == 0)
        {
            library.Items.Add(Controls.Greyed(nothing));
        }
        var withheld = LibraryRom.Withheld(roms, socket);
        if (withheld.Count > 0)
        {
            library.Items.Add(new MenuFlyoutSeparator());
            library.Items.Add(CommandMenus.Item(LibraryRom.WithheldLine(withheld.Count), () => _ = ShowWithheld(withheld)));
        }
        return library;
    }

    private async Task ShowWithheld(IReadOnlyList<LibraryRom> roms)
    {
        var list = new StackPanel { Spacing = 10 };
        list.Children.Add(new TextBlock { Text = "This machine could take these ROMs once it has what each needs.", TextWrapping = TextWrapping.Wrap });
        foreach (var rom in roms)
        {
            list.Children.Add(new StackPanel { Children = { Controls.Heading(rom.Title), Controls.Note(rom.Reason) } });
        }
        await Dialogs.Show(new ContentDialog { XamlRoot = XamlRoot, Title = "ROMs That Need Hardware", Content = new ScrollViewer { Content = list }, CloseButtonText = "Close" });
    }

    /// <summary>A ROM as its title over its file's name, or the file's name alone.</summary>
    private sealed class ImageText
    {
        private string _image = "";
        public TextBlock Title { get; } = new() { TextWrapping = TextWrapping.Wrap };
        public TextBlock Filename { get; } = Controls.Note();

        public async void Show(MachineConfiguration configuration, string image, string title)
        {
            _image = image;
            var filename = Client.Storage.ServerPath.FilenameOf(image);
            ToolTipService.SetToolTip(Title, image.Length > 0 ? image : null);
            Set(title, filename);
            if (title.Length == 0 && image.Length > 0 && await configuration.Describe(image) is { DisplayTitle: { Length: > 0 } known } && _image == image)
            {
                Set(known, filename);
            }
        }

        public void ShowNoImage(string text)
        {
            _image = "";
            ToolTipService.SetToolTip(Title, null);
            Set("", text);
        }

        private void Set(string title, string filename)
        {
            Title.Text = title.Length > 0 ? title : filename;
            Filename.Say(title.Length > 0 && title != filename ? filename : "");
        }
    }

    private sealed partial class MosRow : StackPanel
    {
        private const string Pointer = "/mos_image_uri";
        private readonly MemorySection _section;
        private readonly ImageText _image = new();
        private readonly DiagnosticLine _diagnostics = new();

        public MosRow(MemorySection section)
        {
            _section = section;
            Spacing = 4;
            var label = section.Schema.Section(Pointer[1..])?["label"]?.GetValue<string>() ?? "MOS ROM";
            var more = Controls.MenuButton($"Choose the {label}", menu =>
            {
                menu.Items.Add(CommandMenus.Item("Browse for ROM Image...", async () =>
                {
                    if (await section.ChooseImage("mos-rom", label) is { } filepath)
                    {
                        Set(filepath);
                    }
                }));
                menu.Items.Add(section.LibraryMenu(section.Configuration.IsLibraryListed ? section.Configuration.LibraryRoms : null, "mos", "No library MOS ROMs for this machine", rom => Set(rom.Id)));
                var useDefault = CommandMenus.Item("Use Default", () => section.Draft.Revert(Pointer));
                useDefault.IsEnabled = section.Draft.IsChanged(Pointer);
                menu.Items.Add(useDefault);
            });
            Children.Add(Controls.Columns(8, (new StackPanel { Children = { Controls.Heading(label), _image.Title, _image.Filename } }, true), (more, false)));
            Children.Add(_diagnostics);
        }

        public void Update()
        {
            _image.Show(_section.Configuration, _section.Draft.Text(Pointer), "");
            _diagnostics.Show(_section.Configuration.Diagnostics.Where(d => d.IsAt(Pointer)));
        }

        private void Set(string image) => _section.Draft.Set(Pointer, image);
    }

    private sealed partial class SocketRow : StackPanel
    {
        private static readonly (string Type, string Name)[] Kinds = new[] { ("rom", "ROM"), ("ram", "RAM"), ("empty", "Empty") };
        private readonly MemorySection _section;
        private readonly TextBlock _label = Controls.Heading(""), _caption = Controls.Note();
        private readonly ImageText _image = new();
        private readonly PickList _kind = new() { MinWidth = 100, VerticalAlignment = VerticalAlignment.Center };
        private readonly ToggleButton _lock = new() { VerticalAlignment = VerticalAlignment.Center, Padding = new Thickness(8, 6, 8, 6) };
        private readonly UiButton _more;
        private readonly HyperlinkButton _fit = new() { Content = "Fit a Cartridge in Peripherals", VerticalAlignment = VerticalAlignment.Center };
        private readonly DiagnosticLine _diagnostics = new();
        private IReadOnlyList<DraftSocket> _sockets = Array.Empty<DraftSocket>();
        private int _index;
        private List<(string Type, string Name)> _offered = [];

        public SocketRow(MemorySection section)
        {
            _section = section;
            Spacing = 4;
            AutomationProperties.SetName(_lock, "Write-protected");
            ToolTipService.SetToolTip(_lock, "Write-Protect");
            _more = Controls.MenuButton("Actions for this socket", FillMenu);
            Children.Add(Controls.Columns(8, (new StackPanel { Children = { _label, _image.Title, _image.Filename, _caption } }, true),
                (_fit, false), (_lock, false), (_kind, false), (_more, false)));
            Children.Add(_diagnostics);
            _kind.Picked += index => _ = ChangeKind(_offered[index].Type);
            _lock.Click += (_, _) => ToggleProtection();
            _fit.Click += (_, _) => section.Page.Reveal(SectionKind.Peripherals, Socket.PointId);
        }

        public DraftSocket Socket => _sockets[_index];

        private SidewaysDraft Sideways => new(_section.Draft, _section.Schema);

        public void Update(IReadOnlyList<DraftSocket> sockets, int index)
        {
            (_sockets, _index) = (sockets, index);
            var sideways = Sideways;
            var content = sideways.Content(Socket);
            _label.Text = Socket.Label;
            var slots = $"{(Socket.Slots.Count == 1 ? "Slot" : "Slots")} {string.Join(", ", Socket.Slots)}";
            // On some boards the slot is all the name a socket has.
            _caption.Say((slots == Socket.Label ? $"Priority {Socket.Priority}" : $"{slots}, priority {Socket.Priority}")
                + (Socket.PointId.Length == 0 ? "" : Socket.IsUnfitted ? $"; a cartridge in the {Socket.PointName} provides this socket" : $"; {Socket.Provider} in the {Socket.PointName}"));
            var name = slots == Socket.Label ? Socket.Label : $"{Socket.Label}, slot {Socket.Priority}";
            AutomationProperties.SetName(_more, $"Actions for {name}");
            AutomationProperties.SetName(_kind, $"What is in {name}");
            _fit.ShowIf(Socket.IsUnfitted);
            // What goes with the MOS changes with the MOS alone (client specification 5.8).
            var isEditable = !Socket.IsUnfitted && !content.IsFromMos;
            _kind.ShowIf(isEditable);
            _more.ShowIf(isEditable);
            _lock.ShowIf(isEditable && content.Type == "ram" && Socket.Can("write_protect"));
            _lock.IsChecked = content.IsWriteProtected;
            _lock.Content = Controls.Icon(content.IsWriteProtected ? "\uE72E" : "\uE785");
            _offered = Kinds.Where(k => Socket.Can(k.Type) || k.Type == content.Type).ToList();
            _kind.Show(_offered.Select(k => k.Name), _offered.FindIndex(k => k.Type == content.Type));
            _kind.IsEnabled = _offered.Count > 1;
            if (Socket.IsUnfitted)
            {
                _image.ShowNoImage("No cartridge");
            }
            else if (content.Type == "rom" && content.Image.Length > 0)
            {
                _image.Show(_section.Configuration, content.Image, _section.Fitted.TitleAt(Socket));
            }
            else
            {
                _image.ShowNoImage(content.Type switch
                {
                    "rom" => "ROM (no image)",
                    "ram" when content.Image.Length > 0 => $"Sideways RAM (preload: {Client.Storage.ServerPath.FilenameOf(content.Image)})",
                    "ram" => "Sideways RAM",
                    _ => "Empty",
                });
            }
            var entry = sideways.EntryIndex(Socket);
            _diagnostics.Show(_section.Configuration.Diagnostics.Where(d => entry is not null && d.IsAt($"/sideways_bank/slots/{entry}")));
        }

        private async Task ChangeKind(string type)
        {
            if (type == "rom")
            {
                // A ROM is an image: without one there is no change.
                if (!await Browse())
                {
                    Update(_sockets, _index);
                }
                return;
            }
            _section.Fitted.Set(Socket, new(type));
        }

        private async Task<bool> Browse()
        {
            var socket = Socket;
            if (await _section.ChooseImage("sideways-rom", socket.Label) is not { } filepath)
            {
                return false;
            }
            var content = Sideways.Content(socket);
            _section.Fitted.Set(socket, content.Type == "ram" ? content with { Image = filepath } : new("rom", filepath));
            return true;
        }

        private void ToggleProtection()
        {
            var content = Sideways.Content(Socket);
            Sideways.Set(Socket, content with { IsWriteProtected = !content.IsWriteProtected });
        }

        private async Task FillMenu(MenuFlyout menu)
        {
            var (socket, content) = (Socket, Sideways.Content(Socket));
            // A set goes in and comes out by its first part.
            var isFurtherPart = _section.Fitted.PartAt(socket) is { Number: > 1 };
            if (!isFurtherPart)
            {
                var browse = CommandMenus.Item("Browse for ROM Image...", () => _ = Browse());
                browse.IsEnabled = socket.Can("rom") || content.Type == "ram";
                menu.Items.Add(browse);
                if (socket.Can("rom"))
                {
                    var roms = await _section.Configuration.LibraryRomsFor(socket);
                    menu.Items.Add(_section.LibraryMenu(roms, "sideways", "No library ROMs for this slot", rom => _section.Fitted.Fit(socket, rom)));
                }
            }
            var clear = CommandMenus.Item("Clear", () => _section.Fitted.Clear(socket));
            clear.IsEnabled = content.Type != "empty" && socket.Can("empty");
            menu.Items.Add(clear);
            if (!isFurtherPart && content.Image.Length > 0)
            {
                menu.Items.Add(CommandMenus.Item("Copy Path", () => Controls.Copy(content.Image)));
                if (Path.IsPathFullyQualified(content.Image))
                {
                    menu.Items.Add(CommandMenus.Item("Show in Folder", () => FileDialogs.Reveal(content.Image)));
                }
            }
            if (content.Type == "ram" && socket.Can("write_protect"))
            {
                var protect = new ToggleMenuFlyoutItem { Text = "Write-Protect", IsChecked = content.IsWriteProtected };
                protect.Click += (_, _) => ToggleProtection();
                menu.Items.Add(protect);
            }
            menu.Items.Add(new MenuFlyoutSeparator());
            AddMove(menu, "Move Up", -1);
            AddMove(menu, "Move Down", 1);
            if (!isFurtherPart)
            {
                menu.Items.Add(new MenuFlyoutSeparator());
                var revert = CommandMenus.Item("Revert to Default", () => Sideways.Set(socket, Sideways.Resolved(socket)));
                revert.IsEnabled = Sideways.IsChanged(socket);
                menu.Items.Add(revert);
            }
        }

        private void AddMove(MenuFlyout menu, string text, int step)
        {
            var other = _index + step is var at && at >= 0 && at < _sockets.Count && !_sockets[at].IsUnfitted && !Sideways.Content(_sockets[at]).IsFromMos ? _sockets[at] : null;
            var socket = Socket;
            var item = CommandMenus.Item(text, () => Sideways.Swap(socket, other!));
            item.IsEnabled = other is not null && other.Can(Sideways.Content(socket).Type) && socket.Can(Sideways.Content(other).Type);
            menu.Items.Add(item);
        }
    }
}
