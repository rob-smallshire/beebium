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

namespace Beebium.Client.Storage;

/// <summary>The storage a machine's peripherals provide, hard discs above all: fixed for the life of a server.</summary>
public sealed class SessionPeripheralStorage
{
    public SessionPeripheralStorage(MachineSession session, Action<string> log) =>
        session.Connected += async () =>
        {
            var link = session.Link!;
            var service = new PeripheralExtensionService.PeripheralExtensionServiceClient(link.Channel);
            var listing = (await link.Ask(o => service.ListExtensionsAsync(new ListExtensionsRequest(), o), log)).Value;
            if (!link.Ended.IsCancellationRequested)
            {
                Devices = listing?.Extensions.SelectMany(e => e.StorageDevices).ToList() ?? [];
                Changed?.Invoke();
            }
        };

    public event Action? Changed;

    public IReadOnlyList<StorageDevice> Devices { get; private set; } = [];
}
