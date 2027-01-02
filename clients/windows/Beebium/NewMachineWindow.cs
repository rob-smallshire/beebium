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
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Windows.Graphics;

namespace Beebium;

/// <summary>Where it is said how the starting of a machine goes.</summary>
public interface ILaunchNotices
{
    /// <summary>Says what is being done, until it is done.</summary>
    void ShowBusy(string text);
    void ShowDone();
    void ShowFailure(string title, string message);
}

/// <summary>
/// A machine configured before it is started: the preset it is made from,
/// chosen at the top, and what it is changed to beneath.
/// </summary>
internal sealed partial class NewMachineWindow : Window, ILaunchNotices
{
    private const double LabelWidth = 130;
    private readonly ServerLocation _servers;
    private readonly ComboBox _picker = new() { HorizontalAlignment = HorizontalAlignment.Stretch };
    private readonly TextBlock _about = Controls.Note();
    private readonly InfoBar _notice = new() { IsOpen = false };
    private readonly ContentControl _page = new() { IsTabStop = false, HorizontalContentAlignment = HorizontalAlignment.Stretch, VerticalContentAlignment = VerticalAlignment.Stretch };
    private PresetListing _preset;
    private bool _isClosed, _isFilling;

    public NewMachineWindow(ServerLocation servers, PresetListing preset)
    {
        (_servers, _preset) = (servers, preset);
        Title = "New Machine";
        AppWindow.SetIcon(Path.Combine(AppContext.BaseDirectory, "Assets", "beebium.ico"));
        var scale = Native.ScaleOf(this);
        AppWindow.Resize(new SizeInt32((int)(820 * scale), (int)(760 * scale)));
        AutomationProperties.SetName(_picker, "Machine Preset");
        var root = new Grid { Background = Controls.ThemeBrush("SolidBackgroundFillColorBaseBrush"), Padding = new Thickness(16), RowSpacing = 10 };
        var top = new StackPanel { Spacing = 4, Children = { Labelled("Machine Preset", _picker), Labelled("", _about) } };
        foreach (var (part, height) in new (FrameworkElement, GridLength)[] { (_notice, GridLength.Auto), (top, GridLength.Auto), (_page, new(1, GridUnitType.Star)) })
        {
            Grid.SetRow(part, root.RowDefinitions.Count);
            root.RowDefinitions.Add(new() { Height = height });
            root.Children.Add(part);
        }
        Content = root;
        root.PreviewKeyDown += (_, e) => e.Handled = CommandMenus.RunShortcut(this, e, command =>
        {
            if (command != Client.Application.WindowCommand.CloseWindow)
            {
                return false;
            }
            DispatcherQueue.TryEnqueue(Close);
            return true;
        });
        _picker.SelectionChanged += (_, _) =>
        {
            if (!_isFilling && (_picker.SelectedItem as ComboBoxItem)?.Tag is PresetListing chosen && chosen.Id != _preset.Id)
            {
                Load(chosen);
            }
        };
        // Presets may have come or gone in the home window meanwhile.
        Activated += (_, e) =>
        {
            if (e.WindowActivationState != WindowActivationState.Deactivated)
            {
                Fill();
            }
        };
        Closed += (_, _) => _isClosed = true;
        Fill();
        Load(preset);
    }

    /// <summary>A part of the form beside what it is.</summary>
    public static Grid Labelled(string label, FrameworkElement part)
    {
        var text = new TextBlock { Text = label, Width = LabelWidth, VerticalAlignment = VerticalAlignment.Center };
        return Controls.Columns(8, (text, false), (part, true));
    }

    public void Choose(PresetListing preset)
    {
        Fill();
        _picker.SelectedItem = ItemFor(preset);
    }

    public void ShowBusy(string text) => Show(InfoBarSeverity.Informational, text, "", isClosable: false);

    public void ShowDone()
    {
        if (!_isClosed)
        {
            _notice.IsOpen = false;
        }
    }

    public void ShowFailure(string title, string message) => Show(InfoBarSeverity.Error, title, message, isClosable: true);

    private void Show(InfoBarSeverity severity, string title, string message, bool isClosable)
    {
        if (!_isClosed)
        {
            (_notice.Severity, _notice.Title, _notice.Message) = (severity, title, message);
            (_notice.IsClosable, _notice.IsOpen) = (isClosable, true);
        }
    }

    private ComboBoxItem? ItemFor(PresetListing preset) => _picker.Items.OfType<ComboBoxItem>().FirstOrDefault(i => (i.Tag as PresetListing)?.Id == preset.Id);

    private void Fill()
    {
        var presets = App.Current.Presets.Presets;
        if (presets.Select(p => (p.Id, p.Name, p.IsBase)).SequenceEqual(
            _picker.Items.OfType<ComboBoxItem>().Select(i => i.Tag).OfType<PresetListing>().Select(p => (p.Id, p.Name, p.IsBase))))
        {
            return;
        }
        _isFilling = true;
        _picker.Items.Clear();
        foreach (var group in PresetGroup.Of(presets))
        {
            _picker.Items.Add(new ComboBoxItem { Content = group.Title, IsEnabled = false });
            foreach (var part in group.Parts)
            {
                if (part != group.Parts[0])
                {
                    var separator = new ComboBoxItem { Content = Controls.Divider(), IsEnabled = false, MinHeight = 0, Padding = new Thickness(11, 0, 11, 0), HorizontalContentAlignment = HorizontalAlignment.Stretch };
                    AutomationProperties.SetAccessibilityView(separator, Microsoft.UI.Xaml.Automation.Peers.AccessibilityView.Raw);
                    _picker.Items.Add(separator);
                }
                foreach (var preset in part)
                {
                    _picker.Items.Add(new ComboBoxItem { Content = preset.Name, Tag = preset });
                }
            }
        }
        _picker.SelectedItem = ItemFor(_preset);
        _isFilling = false;
    }

    private void Load(PresetListing preset)
    {
        _preset = preset;
        _about.Say(preset.Description);
        ShowDone();
        App.Current.Settings.Update(s => s with { LastPresetId = preset.Id });
        _page.Content = new ConfiguratorPage(this, preset, _servers);
    }
}
