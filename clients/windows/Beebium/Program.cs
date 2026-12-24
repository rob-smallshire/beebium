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
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;

namespace Beebium;

/// <summary>
/// The entry point, in place of the one XAML would generate: some starts end
/// without a window, the request handed to the client already running.
/// </summary>
internal static class Program
{
    private static readonly TimeSpan HandOverPatience = TimeSpan.FromSeconds(10);

    [STAThread]
    private static void Main(string[] args)
    {
        var start = StartRequest.From(args, Environment.CurrentDirectory);
        if (start.Action != StartAction.Open)
        {
            SetRegistration(start.Action == StartAction.Register);
            return;
        }
        var name = SingleInstance.NameFor(UserDirectories.ForThisUser.RootDirpath);
        using var instance = SingleInstance.Claim(name);
        // One that does not answer is on its way out, or stuck: this one then runs beside it.
        if (instance is null && SingleInstance.Send(name, start.Request, HandOverPatience, Native.LetComeForward).GetAwaiter().GetResult())
        {
            return;
        }
        WinRT.ComWrappersSupport.InitializeComWrappers();
        Application.Start(parameters =>
        {
            SynchronizationContext.SetSynchronizationContext(new DispatcherQueueSynchronizationContext(DispatcherQueue.GetForCurrentThread()));
            _ = new App(start.Request, instance);
        });
    }

    /// <summary>Makes this copy the one Windows opens links and saved machines with, or none.</summary>
    /// <returns>Whether that changed anything.</returns>
    public static bool SetRegistration(bool isRegistered)
    {
        using var classes = ShellRegistration.OpenUserClasses();
        var isChanged = true;
        if (isRegistered)
        {
            isChanged = ShellRegistration.Register(classes, Environment.ProcessPath!);
        }
        else
        {
            ShellRegistration.Unregister(classes);
        }
        if (isChanged)
        {
            Native.TellShellOfAssociations();
        }
        return isChanged;
    }
}
