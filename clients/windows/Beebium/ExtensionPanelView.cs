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

using Beebium.Client.Connection;
using Beebium.Client.Peripherals;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>An extension's own panel, wherever the sidebar has it; nothing while the extension shows none.</summary>
internal sealed partial class ExtensionPanelView : ContentControl
{
    private readonly MachineSession _session;
    private readonly ExtensionPanel _panel;
    private readonly ControlView _view = new();
    private readonly TextBlock _refusal = Controls.Note();

    public ExtensionPanelView(MachineSession session, string id)
    {
        _session = session;
        _panel = new ExtensionPanel(session, id, App.Current.Log);
        IsTabStop = false;
        HorizontalContentAlignment = HorizontalAlignment.Stretch;
        Content = new StackPanel { Spacing = 4, Children = { _view, _refusal } };
        _view.Acted += request => _ = _panel.Dispatch(request);
        _panel.Changed += Update;
        Update();
    }

    public bool IsShown { set => _panel.IsShown = value; }

    private void Update()
    {
        this.ShowIf(_panel.View is not null);
        IsEnabled = !_panel.IsStale;
        Opacity = _panel.IsStale ? 0.5 : 1;
        _refusal.Say(_panel.Refusal);
        if (_panel.View is { } view)
        {
            _view.ArePathsLocal = _session.IsServerLocal;
            _view.Show(view);
        }
    }
}

/// <summary>The panels of the extensions there are, by id: one kept keeps the edit under way in it.</summary>
internal sealed class ExtensionPanels(MachineSession session)
{
    private readonly Dictionary<string, ExtensionPanelView> _views = [];

    public bool IsShown
    {
        get;
        set
        {
            field = value;
            foreach (var view in _views.Values)
            {
                view.IsShown = value;
            }
        }
    }

    /// <summary>The panels of these, taken from wherever they are now; others are let go.</summary>
    public IReadOnlyDictionary<string, ExtensionPanelView> For(IEnumerable<string> ids)
    {
        var wanted = ids.ToHashSet();
        foreach (var (id, view) in _views.ToList())
        {
            (view.Parent as Panel)?.Children.Remove(view);
            if (!wanted.Contains(id))
            {
                view.IsShown = false;
                _views.Remove(id);
            }
        }
        foreach (var id in wanted.Where(id => !_views.ContainsKey(id)))
        {
            _views[id] = new ExtensionPanelView(session, id) { IsShown = IsShown };
        }
        return _views;
    }
}
