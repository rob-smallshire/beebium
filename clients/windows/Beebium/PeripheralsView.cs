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
using Beebium.Client.Controllers;
using Beebium.Client.Peripherals;
using Beebium.Client.Pointing;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;

namespace Beebium;

/// <summary>What is attached to the machine, by where, each with its own panel (client specification 12.3).</summary>
internal sealed partial class PeripheralsView : StackPanel, ISidebarMode
{
    private const string SerialPort = "serial-port";
    private const double Indent = 16;
    private readonly SessionPeripherals _peripherals;
    private readonly SessionPointers _pointers;
    private readonly SessionControllers _controllers;
    private readonly ExtensionPanels _panels;
    private readonly TextBlock _serial = Controls.Note();

    public PeripheralsView(MachineSession session, SessionPeripherals peripherals, SessionPointers pointers, SessionControllers controllers)
    {
        (_peripherals, _pointers, _controllers, _panels) = (peripherals, pointers, controllers, new ExtensionPanels(session));
        pointers.Changed += Update;
        controllers.Changed += Update;
        Spacing = 8;
        Padding = new Thickness(12);
        _peripherals.Changed += Update;
        _peripherals.SerialChanged += () => _serial.Say(_peripherals.Serial);
        Update();
    }

    public bool IsShown { set => _peripherals.IsShown = _panels.IsShown = value; }

    private void Update()
    {
        Children.Clear();
        var panels = _panels.For(_peripherals.Groups.SelectMany(g => g.Nodes).SelectMany(WithChildren).Where(n => n.HasPanel).Select(n => n.Id));
        foreach (var group in _peripherals.Groups)
        {
            Children.Add(Controls.Heading(group.Name));
            if (group.Point == SerialPort)
            {
                Children.Add(_serial);
            }
            foreach (var node in group.Nodes)
            {
                Add(node, 0, panels);
            }
        }
        if (Children.Count == 0)
        {
            Children.Add(Controls.Note(!_peripherals.IsLoaded ? "Loading..."
                : _peripherals.Failure.Length > 0 ? $"The peripherals could not be listed: {_peripherals.Failure}"
                : "This machine has no peripherals."));
        }
    }

    // A menu, since a ComboBox takes no choice without taking the keyboard from the machine too.
    private static StackPanel GamepadPicker(ControlGroup group, Thickness indent)
    {
        static string NameOf(int? gamepad) => gamepad is { } n ? $"Gamepad {n + 1}" : "No gamepad";
        var menu = new MenuFlyout();
        var picker = new DropDownButton { Content = NameOf(group.Gamepad), Flyout = menu, HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Left };
        AutomationProperties.SetName(picker, $"Gamepad for {group.Name}");
        var problem = Controls.Note();
        problem.Say(group.Problem);
        foreach (var gamepad in Enumerable.Range(0, SessionControllers.Gamepads).Select(n => (int?)n).Prepend(null))
        {
            menu.Items.Add(CommandMenus.Item(NameOf(gamepad), () =>
            {
                group.Gamepad = gamepad;
                picker.Content = NameOf(gamepad);
                problem.Say("");
            }));
        }
        return new StackPanel { Margin = indent, Spacing = 4, Children = { Controls.Caption(group.Name), picker, problem } };
    }

    private static IEnumerable<PeripheralNode> WithChildren(PeripheralNode node) => node.Children.SelectMany(WithChildren).Prepend(node);

    private void Add(PeripheralNode node, int depth, IReadOnlyDictionary<string, ExtensionPanelView> panels)
    {
        var indent = new Thickness(Indent * depth, 0, 0, 0);
        var name = new TextBlock { Text = node.Name, FontWeight = FontWeights.Medium, TextWrapping = TextWrapping.Wrap, Margin = indent };
        ToolTipService.SetToolTip(name, node.Description.Length > 0 ? node.Description : null);
        Children.Add(name);
        if (node.AlsoAt.Count > 0)
        {
            var also = Controls.Note($"Also on: {string.Join(", ", node.AlsoAt)}");
            also.Margin = indent;
            Children.Add(also);
        }
        if (_pointers.Devices.FirstOrDefault(d => d.PointerId == node.Id) is { } pointer)
        {
            var legend = Controls.Note(HostPointer.Legend(pointer));
            legend.Margin = indent;
            Children.Add(legend);
        }
        foreach (var group in _controllers.Groups.Where(g => g.Controller.ControllerId == node.Id))
        {
            Children.Add(GamepadPicker(group, indent));
        }
        if (node.HasPanel)
        {
            var panel = panels[node.Id];
            panel.Margin = new Thickness(Indent * (depth + 1), 0, 0, 0);
            Children.Add(panel);
        }
        foreach (var child in node.Children)
        {
            Add(child, depth + 1, panels);
        }
    }
}
