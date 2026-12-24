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
    void OpenPropertyStore(uint access, out nint properties);
    void GetId(out nint id);
    void GetState(out uint state);
}

[GeneratedComInterface, Guid("0BD7A1BE-7A1A-44DB-8397-CC5392387B5E")]
internal partial interface IMMDeviceCollection
{
    void GetCount(out uint count);
    void Item(uint index, out nint device);
}

[GeneratedComInterface, Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99")]
internal partial interface IPropertyStore
{
    void GetCount(out uint count);
    void GetAt(uint index, out PropertyKey key);
    void GetValue(in PropertyKey key, out PropertyVariant value);
}

/// <summary>A PROPVARIANT, of which only a string is read.</summary>
[StructLayout(LayoutKind.Sequential)]
internal struct PropertyVariant
{
    public ushort Type;
    private readonly ushort _reserved1, _reserved2, _reserved3;
    public nint Value;
    private readonly nint _rest;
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

[StructLayout(LayoutKind.Sequential)]
internal struct AudioClientProperties
{
    public uint Size;
    public int IsOffload;
    public int Category;
    public int Options;
}

[GeneratedComInterface, Guid("726778CD-F60A-4EDA-82DE-E47610CD78AA")]
internal partial interface IAudioClient2 : IAudioClient
{
    void IsOffloadCapable(int category, out int isCapable);
    [PreserveSig] int SetClientProperties(in AudioClientProperties properties);
}

[GeneratedComInterface, Guid("C8ADBD64-E71E-48A0-A4DE-185C395CD317")]
internal partial interface IAudioCaptureClient
{
    void GetBuffer(out nint data, out uint frames, out uint flags, out ulong devicePosition, out ulong time);
    void ReleaseBuffer(uint frames);
    void GetNextPacketSize(out uint frames);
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
    public const int Shared = 0, Render = 0, Input = 1, Console = 0;
    public const uint EventCallback = 0x00040000, NoPersist = 0x00080000, RateAdjust = 0x00100000,
                      SrcDefaultQuality = 0x08000000, AutoConvertPcm = 0x80000000;
    public const uint BufferSilent = 2;
    private const uint InProcess = 1, Active = 1, ReadOnly = 0;
    private const int RawStream = 1;
    private const ushort StringType = 31;
    private static readonly PropertyKey NameKey = new() { Format = new Guid("A45C254E-DF1C-4EFD-8020-67D146A850E0"), Id = 14 };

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

    public static IAudioClient2 ActivateInput(IMMDeviceEnumerator enumerator, string id)
    {
        var device = Device(enumerator, id);
        try
        {
            device.Activate(typeof(IAudioClient2).GUID, InProcess, 0, out var client);
            return Own<IAudioClient2>(client);
        }
        finally
        {
            Release(device);
        }
    }

    /// <summary>Asks for the device's sound without the effects its driver would put on it.</summary>
    public static bool TryUseRawStream(IAudioClient2 client) => client.SetClientProperties(new AudioClientProperties
    {
        Size = (uint)Marshal.SizeOf<AudioClientProperties>(),
        Options = RawStream,
    }) >= 0;

    public static IReadOnlyList<AudioInput> ActiveInputs(IMMDeviceEnumerator enumerator)
    {
        enumerator.EnumAudioEndpoints(Input, Active, out var found);
        var devices = Own<IMMDeviceCollection>(found);
        try
        {
            devices.GetCount(out var count);
            var inputs = new List<AudioInput>();
            for (var i = 0u; i < count; i++)
            {
                devices.Item(i, out var item);
                var device = Own<IMMDevice>(item);
                try
                {
                    device.GetId(out var id);
                    inputs.Add(new AudioInput(TakeString(id), FriendlyName(device)));
                }
                finally
                {
                    Release(device);
                }
            }
            return inputs;
        }
        finally
        {
            Release(devices);
        }
    }

    public static bool IsActive(IMMDeviceEnumerator enumerator, string id)
    {
        var device = Device(enumerator, id);
        try
        {
            device.GetState(out var state);
            return state == Active;
        }
        finally
        {
            Release(device);
        }
    }

    public static unsafe OutputFormat MixFormat(IAudioClient client)
    {
        client.GetMixFormat(out var format);
        try
        {
            // The plain structure ends with the size of what follows it.
            var extra = *(ushort*)(format + OutputFormat.PlainSize - sizeof(ushort));
            return OutputFormat.Read(new ReadOnlySpan<byte>((void*)format, OutputFormat.PlainSize + extra));
        }
        finally
        {
            Marshal.FreeCoTaskMem(format);
        }
    }

    private static IMMDevice Device(IMMDeviceEnumerator enumerator, string id)
    {
        var text = Marshal.StringToCoTaskMemUni(id);
        try
        {
            enumerator.GetDevice(text, out var device);
            return Own<IMMDevice>(device);
        }
        finally
        {
            Marshal.FreeCoTaskMem(text);
        }
    }

    private static string FriendlyName(IMMDevice device)
    {
        device.OpenPropertyStore(ReadOnly, out var opened);
        var properties = Own<IPropertyStore>(opened);
        try
        {
            properties.GetValue(NameKey, out var value);
            return value.Type == StringType ? TakeString(value.Value) : "Unnamed input";
        }
        finally
        {
            Release(properties);
        }
    }

    private static string TakeString(nint text)
    {
        var taken = Marshal.PtrToStringUni(text) ?? "";
        Marshal.FreeCoTaskMem(text);
        return taken;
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
