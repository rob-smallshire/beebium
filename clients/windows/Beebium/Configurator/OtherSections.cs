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
using Beebium.Client.Presets;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

internal sealed partial class PeripheralsSection : SectionView
{
    private readonly AttachmentPointsView _points;
    private readonly DiagnosticLine _problems = new();

    public PeripheralsSection(ConfiguratorPage page) : base(page)
    {
        _points = new(page, p => !DraftSection.ProcessorPoints.Contains(p.Id), hasUnattached: true);
        Children.Add(_points);
        Children.Add(_problems);
    }

    public override void Update()
    {
        _points.Update();
        _problems.Show(Configuration.Diagnostics.Where(d => d.Path == ExtensionsDraft.Pointer));
    }

    public override void Reveal(string target) => _points.Reveal(target);
}

/// <summary>The second processor, and how fast the machine starts (client specification 5.6).</summary>
internal sealed partial class ProcessorSection : SectionView
{
    private const string Pointer = "/speed", Unlimited = "unlimited";
    private static readonly double[] Usual = new[] { 0.25, 0.5, 1, 2, 4, 8 };
    private readonly AttachmentPointsView _tubes;
    private readonly PickList _speed = new() { Header = "Emulation Speed" };
    private readonly DiagnosticLine _problems = new();
    private List<double> _offered = [];

    public ProcessorSection(ConfiguratorPage page) : base(page)
    {
        _tubes = new(page, p => DraftSection.ProcessorPoints.Contains(p.Id), hasUnattached: false);
        Children.Add(_tubes);
        Children.Add(_speed);
        Children.Add(_problems);
        _speed.Picked += index => Draft.Set(Pointer, index < _offered.Count ? _offered[index] : Unlimited);
    }

    public override void Update()
    {
        _tubes.Update();
        var speed = Draft.Get(Pointer) is JsonValue value && value.TryGetValue<double>(out var number) ? number : 0;
        // The preset's own is offered whatever it is, to go back as it came.
        _offered = Usual.Concat(speed > 0 ? new[] { speed } : Array.Empty<double>()).Distinct().Order().ToList();
        _speed.Show(_offered.Select(s => s == 1 ? "1\u00D7 (real time)" : SessionSpeed.Name(s)).Append("Unlimited"),
            speed > 0 ? _offered.IndexOf(speed) : Draft.Text(Pointer) == Unlimited ? _offered.Count : _offered.IndexOf(1));
        _problems.Show(Configuration.Diagnostics.Where(d => d.IsAt(Pointer)));
    }
}

/// <summary>What the machine does as it starts, by the links on its keyboard.</summary>
internal sealed partial class KeyboardSection : SectionView
{
    private const string Pointer = "/startup";
    private readonly LinksLayout _layout;
    private readonly PickList _mode = new() { Header = "Screen mode" };
    private readonly CheckBox _autoBoot = new() { Content = "Auto-boot" };
    private readonly List<CheckBox> _links = [];
    private readonly CommitBox _hex = new() { Header = "Hexadecimal", MinWidth = 100 }, _decimal = new() { Header = "Decimal", MinWidth = 100 };
    private readonly DiagnosticLine _problems = new();

    public KeyboardSection(ConfiguratorPage page) : base(page)
    {
        _layout = LinksLayout.From(Schema)!;
        Children.Add(_mode);
        Children.Add(new StackPanel { Children = { _autoBoot, Controls.Note("With auto-boot, a reset or BREAK boots the disc and SHIFT with it does not.") } });
        var links = new StackPanel { Children = { Controls.Heading("Links") } };
        foreach (var link in _layout.Bits)
        {
            var box = new CheckBox { Content = $"{link.Link}: {link.Label}" };
            ToolTipService.SetToolTip(box, link.Description.Length > 0 ? link.Description : null);
            box.Click += (_, _) => Set(Now.WithLink(link.Bit, box.IsChecked == true));
            _links.Add(box);
            links.Children.Add(box);
        }
        Children.Add(links);
        Children.Add(new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12, Children = { _hex, _decimal } });
        Children.Add(_problems);
        _mode.Picked += mode => Set(Now.WithScreenMode(mode));
        _autoBoot.Click += (_, _) => Set(Now.WithAutoBoot(_autoBoot.IsChecked == true));
        _hex.Committed += text => Take(StartupLinks.ParseHex(text));
        _decimal.Committed += text => Take(StartupLinks.ParseDecimal(text));
    }

    private StartupLinks Now => StartupLinks.Read(_layout, Draft.Get(Pointer));

    public override void Update()
    {
        var now = Now;
        _mode.Show(Enumerable.Range(0, 1 << _layout.ScreenModeBits.Count).Select(m => $"MODE {m}"), now.ScreenMode);
        _autoBoot.IsChecked = now.IsAutoBoot;
        for (var i = 0; i < _links.Count; i++)
        {
            _links[i].IsChecked = now.IsLinkMade(_layout.Bits[i].Bit);
        }
        _hex.Show($"{now.Value:X2}");
        _decimal.Show($"{now.Value}");
        _problems.Show(Configuration.Diagnostics.Where(d => d.IsAt(Pointer)));
    }

    // Something that is not a byte is put back to what it was.
    private void Take(int? value) => Set(value is { } links ? Now with { Value = links } : Now);

    private void Set(StartupLinks links)
    {
        Draft.Set(Pointer, links.ToJson());
        Update();
    }
}

/// <summary>Econet: whether there is any, the station and what carries it.</summary>
internal sealed partial class NetworkSection : SectionView
{
    private const string Econet = "/econet", Station = "/econet/station", Transport = "/econet/transport";
    private readonly StationLimits _limits;
    private readonly CheckBox _isFitted = new() { Content = "Econet" };
    private readonly StackPanel _body = new() { Spacing = 14 }, _form = new();
    private readonly PickList _mode = new() { Header = "Station" };
    private readonly CommitBox _number = new() { MinWidth = 80 }, _low = new() { MinWidth = 80 }, _high = new() { MinWidth = 80 };
    private readonly StackPanel _range;
    private readonly TextBlock _stationNote = Controls.Note(), _transportName = new(), _transportNote = Controls.Note();
    private readonly DiagnosticLine _stationProblems = new(), _transportProblems = new();
    private ParameterFormView? _parameters;
    private string _shown = "";

    public NetworkSection(ConfiguratorPage page) : base(page)
    {
        _limits = StationLimits.From(Schema);
        foreach (var (box, name) in new[] { (_number, "Station number"), (_low, "Lowest station number"), (_high, "Highest station number") })
        {
            AutomationProperties.SetName(box, name);
            box.VerticalAlignment = VerticalAlignment.Bottom;
        }
        var to = new TextBlock { Text = "to", VerticalAlignment = VerticalAlignment.Bottom, Margin = new Thickness(0, 0, 0, 6) };
        _range = new() { Orientation = Orientation.Horizontal, Spacing = 8, Children = { _low, to, _high } };
        var change = new UiButton { Content = "Change..." };
        AutomationProperties.SetName(change, "Change the transport");
        _body.Children.Add(new StackPanel { Spacing = 6, Children = { new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { _mode, _number, _range } }, _stationNote, _stationProblems } });
        _body.Children.Add(new StackPanel { Spacing = 6, Children = { Controls.Heading("Transport"), Controls.Columns(8, (_transportName, true), (change, false)), _transportNote, _form, _transportProblems } });
        Children.Add(_isFitted);
        Children.Add(_body);

        _isFitted.Click += (_, _) => Fit(_isFitted.IsChecked == true);
        _mode.Picked += mode => Set(Now with { Mode = (StationMode)mode });
        _number.Committed += text => Set(Now with { Number = _limits.Read(text, Now.Number) });
        _low.Committed += text => Set(Now with { Low = _limits.Read(text, Now.Low) });
        _high.Committed += text => Set(Now with { High = _limits.Read(text, Now.High) });
        change.Click += (_, _) => _ = ChangeTransport();
    }

    private EconetStation Now => EconetStation.Read(Draft.Get(Station), _limits);
    private string TransportName => MachineDraft.TextOf((Draft.Get(Transport) as JsonObject)?["name"]);

    public override void Update()
    {
        var isFitted = Draft.Get(Econet) is JsonObject;
        _isFitted.IsChecked = isFitted;
        _body.ShowIf(isFitted);
        if (!isFitted)
        {
            return;
        }
        var now = Now;
        _mode.Show(_limits.CanBeAutomatic ? new[] { "Number", "Automatic", "Automatic in a range" } : new[] { "Number" }, (int)now.Mode);
        _number.ShowIf(now.Mode == StationMode.Number);
        _range.ShowIf(now.Mode == StationMode.Range);
        _number.Show($"{now.Number}");
        _low.Show($"{now.Low}");
        _high.Show($"{now.High}");
        _stationNote.Say(now.Mode == StationMode.Number ? $"From {_limits.Min} to {_limits.Max}." : "A free station number is chosen on the network when the machine starts.");
        _stationProblems.Show(Configuration.Diagnostics.Where(d => d.IsAt(Station) || d.Path == Econet));

        var (name, extension) = (TransportName, Schema.Extension(TransportName));
        _transportName.Text = name.Length == 0 ? "None" : extension is { DisplayName.Length: > 0 } ? extension.DisplayName : name;
        _transportNote.Say(name.Length == 0 ? "The Econet hardware is fitted but not connected to any network." : extension?.Description ?? "");
        if (name != _shown)
        {
            _shown = name;
            _form.Children.Clear();
            _parameters = extension?.Parameters.Count > 0 ? new(Page, extension, $"{Transport}/parameters") : null;
            if (_parameters is not null)
            {
                _form.Children.Add(_parameters);
            }
        }
        _parameters?.Update();
        // What is wrong with a parameter is shown with it.
        _transportProblems.Show(Configuration.Diagnostics.Where(d => d.IsAt(Transport) && !(_parameters is not null && d.IsAt($"{Transport}/parameters"))));
    }

    private static JsonObject? Connected(string name) => name.Length == 0 ? null : new() { ["name"] = name, ["parameters"] = new JsonObject() };

    private void Set(EconetStation station)
    {
        Draft.Set(Station, station.ToJson());
        Update();
    }

    private void Fit(bool isFitted) => Draft.Set(Econet, !isFitted ? null : new JsonObject
    {
        ["station"] = _limits.CanBeAutomatic ? "auto" : _limits.Min,
        ["transport"] = Connected(Schema.Transports.FirstOrDefault() ?? ""),
    });

    private async Task ChangeTransport()
    {
        var chosen = await AttachmentChooser.Show(XamlRoot, "Change the Transport", "Change", Schema.Transports.Select(Schema.Extension).OfType<SchemaExtension>().ToList(), Schema,
            new() { Label = "None", Description = "The Econet hardware is fitted but not connected to any network." }, TransportName);
        if (chosen is not null && chosen != TransportName)
        {
            Draft.Set(Transport, Connected(chosen));
        }
    }
}
