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

using System.Collections.Concurrent;

namespace Beebium.Tests.Support;

/// <summary>
/// A stand-in for the UI thread: runs a test's body with a synchronisation
/// context that brings every continuation back to one thread, as WinUI's does.
/// </summary>
public static class UiThread
{
    private sealed class Pump : SynchronizationContext
    {
        public readonly BlockingCollection<(SendOrPostCallback Callback, object? State)> Queue = [];
        public override void Post(SendOrPostCallback d, object? state) => Queue.TryAdd((d, state));
        public override void Send(SendOrPostCallback d, object? state) => throw new NotSupportedException();
    }

    public static void Run(Func<Task> body)
    {
        var before = SynchronizationContext.Current;
        var context = new Pump();
        SynchronizationContext.SetSynchronizationContext(context);
        try
        {
            var task = body();
            while (!task.IsCompleted)
            {
                if (context.Queue.TryTake(out var work, TimeSpan.FromMilliseconds(20)))
                {
                    work.Callback(work.State);
                }
            }
            task.GetAwaiter().GetResult();
        }
        finally
        {
            SynchronizationContext.SetSynchronizationContext(before);
        }
    }

    /// <summary>Lets the UI thread work until the condition holds; fails the test after ten seconds.</summary>
    public static async Task Until(Func<bool> condition, string what)
    {
        for (var deadline = DateTime.UtcNow.AddSeconds(10); !condition(); await Task.Delay(5))
        {
            Assert.True(DateTime.UtcNow < deadline, $"Waited ten seconds for {what}.");
        }
    }
}
