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

using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Microsoft.UI.Dispatching;

namespace Beebium;

/// <summary>
/// Says when the computer sleeps and wakes (docs/frontend-sleep-wake.md),
/// on the UI thread. The display going off alone is neither.
/// </summary>
internal sealed unsafe partial class SystemPower
{
    private const uint DeviceNotifyCallback = 2;
    private const uint Suspend = 4;
    // Sent on every wake; the other resume event only when a user is there.
    private const uint ResumeAutomatic = 0x12;

    private static SystemPower? _instance;
    private readonly DispatcherQueue _uiThread;
    private readonly Action<string> _log;

    public SystemPower(DispatcherQueue uiThread, Action<string> log)
    {
        (_uiThread, _log, _instance) = (uiThread, log, this);
        var parameters = new Parameters { Callback = &OnPowerEvent };
        var error = PowerRegisterSuspendResumeNotification(DeviceNotifyCallback, &parameters, out _);
        if (error != 0)
        {
            log($"sleep and wake will not be noticed: error {error}");
        }
    }

    public event Action? WillSleep, DidWake;

    [StructLayout(LayoutKind.Sequential)]
    private struct Parameters
    {
        public delegate* unmanaged[Stdcall]<nint, uint, nint, uint> Callback;
        public nint Context;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvStdcall)])]
    private static uint OnPowerEvent(nint context, uint type, nint setting)
    {
        if (_instance is { } power && type is Suspend or ResumeAutomatic)
        {
            power._log(type == Suspend ? "the computer is going to sleep" : "the computer woke");
            power._uiThread.TryEnqueue(() => (type == Suspend ? power.WillSleep : power.DidWake)?.Invoke());
        }
        return 0;
    }

    [LibraryImport("powrprof.dll")]
    private static partial uint PowerRegisterSuspendResumeNotification(uint flags, Parameters* recipient, out nint registration);
}
