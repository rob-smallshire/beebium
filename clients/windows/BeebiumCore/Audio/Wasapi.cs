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

using System.Runtime.InteropServices;
using System.Runtime.InteropServices.Marshalling;

namespace Beebium.Client.Audio;

// The parts of WASAPI the client uses, declared by hand from mmdeviceapi.h
// and audioclient.h: each interface's methods in order, up to the last used.
// A method declared void throws on a failing HRESULT.

[GeneratedComInterface, Guid("A95664D2-9614-4F35-A746-DE8DB63617E6")]
internal partial interface IMMDeviceEnumerator
{
    void EnumAudioEndpoints(int flow, uint stateMask, out nint devices);
    void GetDefaultAudioEndpoint(int flow, int role, out nint device);
    void GetDevice(nint id, out nint device);
    void RegisterEndpointNotificationCallback(IMMNotificationClient client);
    void UnregisterEndpointNotificationCallback(IMMNotificationClient client);
}

[GeneratedComInterface, Guid("D666063F-1587-4E43-81F1-B948E807363F")]
internal partial interface IMMDevice
{
    void Activate(in Guid iid, uint clsContext, nint parameters, out nint instance);
}

[StructLayout(LayoutKind.Sequential)]
internal struct PropertyKey
{
    public Guid Format;
    public uint Id;
}

[GeneratedComInterface, Guid("7991EEC9-7E89-4D85-8390-6C703CEC60C0")]
internal partial interface IMMNotificationClient
{
    void OnDeviceStateChanged(nint deviceId, uint state);
    void OnDeviceAdded(nint deviceId);
    void OnDeviceRemoved(nint deviceId);
    void OnDefaultDeviceChanged(int flow, int role, nint deviceId);
    void OnPropertyValueChanged(nint deviceId, PropertyKey key);
}

[GeneratedComInterface, Guid("1CB9AD4C-DBFA-4c32-B178-C2F568A703B2")]
internal partial interface IAudioClient
{
    void Initialize(int shareMode, uint flags, long bufferDuration, long periodicity, nint format, nint session);
    void GetBufferSize(out uint frames);
    void GetStreamLatency(out long latency);
    void GetCurrentPadding(out uint frames);
    [PreserveSig] int IsFormatSupported(int shareMode, nint format, out nint closest);
    void GetMixFormat(out nint format);
    void GetDevicePeriod(out long defaultPeriod, out long minimumPeriod);
    void Start();
    void Stop();
    void Reset();
    void SetEventHandle(nint handle);
    void GetService(in Guid iid, out nint service);
}

[GeneratedComInterface, Guid("F294ACFC-3146-4483-A7BF-ADDCA7C260E2")]
internal partial interface IAudioRenderClient
{
    void GetBuffer(uint frames, out nint data);
    void ReleaseBuffer(uint frames, uint flags);
}

[GeneratedComInterface, Guid("F6E4C0A0-46D9-4FB8-BE21-57A3EF2B626C")]
internal partial interface IAudioClockAdjustment
{
    void SetSampleRate(float rate);
}

internal static partial class Wasapi
{
    public const int Shared = 0, Render = 0, Console = 0;
    public const uint EventCallback = 0x00040000, NoPersist = 0x00080000, RateAdjust = 0x00100000,
                      SrcDefaultQuality = 0x08000000, AutoConvertPcm = 0x80000000;
    public const uint BufferSilent = 2;
    private const uint InProcess = 1;

    private static readonly StrategyBasedComWrappers Wrappers = new();

    public static IMMDeviceEnumerator CreateEnumerator()
    {
        Marshal.ThrowExceptionForHR(CoCreateInstance(
            new Guid("BCDE0395-E52F-467C-8E3D-C4579291692E"), 0, InProcess, typeof(IMMDeviceEnumerator).GUID, out var enumerator));
        return Own<IMMDeviceEnumerator>(enumerator);
    }

    public static IAudioClient ActivateDefault(IMMDeviceEnumerator enumerator)
    {
        enumerator.GetDefaultAudioEndpoint(Render, Console, out var found);
        var device = Own<IMMDevice>(found);
        try
        {
            device.Activate(typeof(IAudioClient).GUID, InProcess, 0, out var client);
            return Own<IAudioClient>(client);
        }
        finally
        {
            Release(device);
        }
    }

    public static T Service<T>(IAudioClient client) where T : class
    {
        client.GetService(typeof(T).GUID, out var service);
        return Own<T>(service);
    }

    /// <summary>Lets the object go now: a device's must not wait for the collector.</summary>
    public static void Release(object? com) => ((ComObject?)com)?.FinalRelease();

    private static T Own<T>(nint unknown) where T : class
    {
        var com = (T)Wrappers.GetOrCreateObjectForComInstance(unknown, CreateObjectFlags.UniqueInstance);
        Marshal.Release(unknown);
        return com;
    }

    public static void JoinMultithreadedApartment() => _ = CoInitializeEx(0, 0);

    /// <summary>The scheduling Windows keeps for sound; without it the thread is merely an urgent one.</summary>
    public static void UseProAudioScheduling()
    {
        uint task = 0;
        _ = AvSetMmThreadCharacteristics("Pro Audio", ref task);
    }

    [LibraryImport("ole32.dll")]
    private static partial int CoInitializeEx(nint reserved, uint model);
    [LibraryImport("ole32.dll")]
    private static partial int CoCreateInstance(in Guid clsid, nint outer, uint context, in Guid iid, out nint instance);
    [LibraryImport("avrt.dll", EntryPoint = "AvSetMmThreadCharacteristicsW", StringMarshalling = StringMarshalling.Utf16)]
    private static partial nint AvSetMmThreadCharacteristics(string task, ref uint index);
}
