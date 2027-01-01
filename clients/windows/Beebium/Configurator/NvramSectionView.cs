// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

/// <summary>
/// The start-up options of a machine that keeps them in battery-backed memory
/// (client specification 5.11), one row for each that the schema has.
/// </summary>
internal sealed partial class NvramSectionView : SectionView
{
    private readonly List<Row> _rows;
    private readonly DiagnosticLine _problems = new();

    public NvramSectionView(ConfiguratorPage page) : base(page)
    {
        Children.Add(Controls.Note("What the machine's firmware keeps in battery-backed memory and reads at a reset, as *CONFIGURE sets it."));
        _rows = NvramSection.From(Schema)!.Options.Select(o => new Row(this, o)).ToList();
        foreach (var row in _rows)
        {
            Children.Add(row);
        }
        Children.Add(_problems);
    }

    private NvramDraft Nvram => new(Draft, Configuration.NvramSeed);

    public override void Update()
    {
        foreach (var row in _rows)
        {
            row.Update();
        }
        // What is wrong with an option is shown with it.
        _problems.Show(Configuration.Diagnostics.Where(d => d.IsAt(NvramDraft.Pointer) && !_rows.Any(r => d.IsAt(r.Pointer))));
    }

    /// <summary>An option's label, the control for its kind, its description and why what was typed was refused.</summary>
    private sealed partial class Row : StackPanel
    {
        private const int BanksAcross = 8;
        private readonly NvramSectionView _section;
        private readonly NvramOption _option;
        private readonly DiagnosticLine _problems = new();
        private readonly List<Action<NvramDraft>> _shows = [];
        private string _refusal = "";
        private int _entries;

        public Row(NvramSectionView section, NvramOption option)
        {
            (_section, _option) = (section, option);
            Spacing = 4;
            if (option.Kind != "flag")
            {
                Children.Add(new TextBlock { Text = option.Label });
            }
            Children.Add(option.Kind switch
            {
                "flag" => Flag(),
                "choice" => Choice(),
                "number" => Number(),
                "numbers" => Numbers(),
                "banks" => Banks(),
                _ => Controls.Note("This version of Beebium cannot edit this option."),
            });
            if (option.Description.Length > 0)
            {
                Children.Add(Controls.Note(option.Description));
            }
            Children.Add(_problems);
        }

        public string Pointer => NvramDraft.PointerTo(_option.Key);

        public void Update()
        {
            var nvram = _section.Nvram;
            foreach (var show in _shows)
            {
                show(nvram);
            }
            var problems = _section.Configuration.Diagnostics.Where(d => d.IsAt(Pointer));
            _problems.Show(_refusal.Length > 0 ? problems.Prepend(new() { Severity = "error", Message = _refusal }) : problems);
        }

        private CheckBox Flag()
        {
            var box = new CheckBox { Content = _option.Label };
            box.Click += (_, _) => Set(n => n.Set(_option, box.IsChecked == true));
            _shows.Add(n => box.IsChecked = n.IsOn(_option));
            return box;
        }

        private PickList Choice()
        {
            var list = new PickList();
            AutomationProperties.SetName(list, _option.Label);
            list.Picked += index => Set(n => n.Set(_option, _option.Choices[index].Value));
            _shows.Add(n => list.Show(_option.Choices.Select(c => c.Title), n.ChoiceIndex(_option)));
            return list;
        }

        private StackPanel Number()
        {
            var field = Field(0, _option.Label);
            var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12, Children = { field } };
            if (_option.None is { } none)
            {
                var box = new CheckBox { Content = none.Title };
                AutomationProperties.SetName(box, $"{_option.Label}: {none.Title}");
                box.Click += (_, _) => Set(n => n.SetNone(_option, box.IsChecked == true));
                row.Children.Add(box);
                _shows.Add(n =>
                {
                    box.IsChecked = n.IsNone(_option);
                    field.ShowIf(!n.IsNone(_option));
                });
            }
            return row;
        }

        private StackPanel Numbers()
        {
            var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12 };
            for (var i = 0; i < _option.Numbers.Count; i++)
            {
                var field = Field(i, $"{_option.Label}, {_option.Numbers[i].Title}");
                field.Header = _option.Numbers[i].Title;
                row.Children.Add(field);
            }
            return row;
        }

        private CommitBox Field(int part, string name)
        {
            var field = new CommitBox { MinWidth = 100 };
            AutomationProperties.SetName(field, name);
            field.Committed += text => _ = Enter(part, text);
            _shows.Add(n => field.Show($"{n.Numbers(_option)[part]}"));
            return field;
        }

        private Grid Banks()
        {
            var grid = new Grid { ColumnSpacing = 4, HorizontalAlignment = HorizontalAlignment.Left };
            var banks = _option.Banks.ToList();
            for (var i = 0; i < BanksAcross; i++)
            {
                grid.ColumnDefinitions.Add(new() { Width = GridLength.Auto });
            }
            for (var i = 0; i < banks.Count; i++)
            {
                if (i % BanksAcross == 0)
                {
                    grid.RowDefinitions.Add(new() { Height = GridLength.Auto });
                }
                var bank = banks[i];
                var box = new CheckBox { Content = $"{bank}", MinWidth = 54 };
                AutomationProperties.SetName(box, $"{_option.Label}, bank {bank}");
                box.Click += (_, _) => Set(n => n.SetBank(_option, bank, box.IsChecked == true));
                _shows.Add(n => box.IsChecked = n.ListedBanks(_option).Contains(bank));
                Grid.SetColumn(box, i % BanksAcross);
                Grid.SetRow(box, i / BanksAcross);
                grid.Children.Add(box);
            }
            return grid;
        }

        private void Set(Action<NvramDraft> change)
        {
            _entries++;
            _refusal = "";
            change(_section.Nvram);
            Update();
        }

        // Refused, the field goes back to what it was at once, and the server is asked why.
        private async Task Enter(int part, string text)
        {
            JsonNode? refused = null;
            Set(n => refused = n.Enter(_option, part, text));
            if (refused is null)
            {
                return;
            }
            var entry = _entries;
            var refusal = await _section.Configuration.NvramRefusal(_option.Key, refused);
            if (entry == _entries)
            {
                _refusal = refusal;
                Update();
            }
        }
    }
}
