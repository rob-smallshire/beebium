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

using System.Net;
using System.Net.NetworkInformation;
using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using Beebium.Client.Connection;

namespace Beebium.Client.Discovery;

/// <summary>
/// Browses for servers with Windows' own DNS-SD (DnsServiceBrowse and
/// DnsServiceResolve in dnsapi), needing no Bonjour. It runs for the life of
/// the process, so what it lends the system is never taken back.
/// </summary>
/// <remarks>
/// A browse record with no time to live is a goodbye; any other announces a
/// service, which is resolved to its address, port and TXT record. A service
/// announced again is resolved again, since a restarted server comes back
/// under the same name on another port.
/// </remarks>
[SupportedOSPlatform("windows")]
public sealed unsafe partial class DnsSdBrowser
{
    private const string QueryName = "_beebium._tcp.local";

    private sealed class Resolution(DnsSdBrowser browser, string name)
    {
        public readonly DnsSdBrowser Browser = browser;
        public readonly string Name = name;
        public nint QueryName, Request, Cancel;

        public void Free()
        {
            Marshal.FreeHGlobal(QueryName);
            Marshal.FreeHGlobal(Request);
            Marshal.FreeHGlobal(Cancel);
        }
    }

    private readonly Lock _gate = new();
    private readonly HashSet<string> _advertised = [];
    private readonly HashSet<string> _resolving = [];
    private readonly Action<string> _log;

    /// <summary>A machine appeared or changed. Raised on a system thread.</summary>
    public event Action<DiscoveredMachine>? Resolved;

    /// <summary>The machine with this key went away. Raised on a system thread.</summary>
    public event Action<string>? Removed;

    public DnsSdBrowser(Action<string> log) => _log = log;

    /// <summary>Starts browsing; false, with the reason logged, if the system will not.</summary>
    public bool Start()
    {
        var request = (BrowseRequest*)Marshal.AllocHGlobal(sizeof(BrowseRequest));
        var cancel = (ServiceCancel*)Marshal.AllocHGlobal(sizeof(ServiceCancel));
        *cancel = default;
        *request = new BrowseRequest
        {
            Version = RequestVersion1,
            QueryName = Marshal.StringToHGlobalUni(QueryName),
            Callback = &OnBrowse,
            Context = GCHandle.ToIntPtr(GCHandle.Alloc(this)),
        };
        var status = DnsServiceBrowse(request, cancel);
        _log($"browsing for {QueryName}: {(status == RequestPending ? "started" : $"error {status}")}");
        return status == RequestPending;
    }

    [UnmanagedCallersOnly]
    private static void OnBrowse(uint status, nint context, DnsRecord* records)
    {
        var browser = (DnsSdBrowser)GCHandle.FromIntPtr(context).Target!;
        try
        {
            for (var record = status == Success ? records : null; record != null; record = record->Next)
            {
                if (record->Type == PtrRecord && Marshal.PtrToStringUni(record->PtrName) is { Length: > 0 } name)
                {
                    if (record->TimeToLive == 0)
                    {
                        browser.Forget(name);
                    }
                    else
                    {
                        browser.Resolve(name);
                    }
                }
            }
            if (status != Success)
            {
                browser._log($"browsing: error {status}");
            }
        }
        catch (Exception e)
        {
            // Nothing may escape into the system's thread.
            browser._log($"browsing: {e}");
        }
        finally
        {
            if (records != null)
            {
                DnsFree(records, FreeRecordList);
            }
        }
    }

    private void Forget(string name)
    {
        lock (_gate)
        {
            if (!_advertised.Remove(name))
            {
                return;
            }
        }
        Removed?.Invoke(name);
    }

    private void Resolve(string name)
    {
        lock (_gate)
        {
            _advertised.Add(name);
            if (!_resolving.Add(name))
            {
                return;
            }
        }
        var resolution = new Resolution(this, name)
        {
            QueryName = Marshal.StringToHGlobalUni(name),
            Request = Marshal.AllocHGlobal(sizeof(ResolveRequest)),
            Cancel = Marshal.AllocHGlobal(sizeof(ServiceCancel)),
        };
        var handle = GCHandle.Alloc(resolution);
        *(ServiceCancel*)resolution.Cancel = default;
        *(ResolveRequest*)resolution.Request = new ResolveRequest
        {
            Version = RequestVersion1,
            QueryName = resolution.QueryName,
            Callback = &OnResolved,
            Context = GCHandle.ToIntPtr(handle),
        };
        var status = DnsServiceResolve((ResolveRequest*)resolution.Request, (ServiceCancel*)resolution.Cancel);
        if (status != RequestPending)
        {
            _log($"resolving {name}: error {status}");
            handle.Free();
            resolution.Free();
            Finish(name, null);
        }
    }

    [UnmanagedCallersOnly]
    private static void OnResolved(uint status, nint context, ServiceInstance* instance)
    {
        var handle = GCHandle.FromIntPtr(context);
        var resolution = (Resolution)handle.Target!;
        var browser = resolution.Browser;
        try
        {
            var machine = status == Success && instance != null ? Read(resolution.Name, instance) : null;
            browser._log(machine is null
                ? $"resolving {resolution.Name}: error {status}"
                : $"resolved {machine.Name} at {machine.Endpoint}{(machine.IsOnThisHost ? ", this host" : "")}");
            browser.Finish(resolution.Name, machine);
        }
        catch (Exception e)
        {
            browser._log($"resolving {resolution.Name}: {e}");
        }
        finally
        {
            if (instance != null)
            {
                DnsServiceFreeInstance(instance);
            }
            handle.Free();
            resolution.Free();
        }
    }

    private void Finish(string name, DiscoveredMachine? machine)
    {
        lock (_gate)
        {
            _resolving.Remove(name);
            // It may have said goodbye meanwhile.
            if (machine is null || !_advertised.Contains(name))
            {
                return;
            }
        }
        Resolved?.Invoke(machine);
    }

    private static DiscoveredMachine? Read(string key, ServiceInstance* instance)
    {
        var fullName = Marshal.PtrToStringUni(instance->InstanceName) ?? key;
        var end = fullName.IndexOf("._", StringComparison.Ordinal);
        var address = instance->Ip4Address != null ? new IPAddress(*instance->Ip4Address)
            : instance->Ip6Address != null ? new IPAddress(new ReadOnlySpan<byte>(instance->Ip6Address, 16)) : null;
        var host = address?.ToString() ?? Marshal.PtrToStringUni(instance->HostName);
        if (string.IsNullOrEmpty(host) || instance->Port == 0)
        {
            return null;
        }
        var txt = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        for (uint i = 0; i < instance->PropertyCount; i++)
        {
            if (Marshal.PtrToStringUni(instance->Keys[i]) is { Length: > 0 } name)
            {
                txt[name] = Marshal.PtrToStringUni(instance->Values[i]) ?? "";
            }
        }
        return new DiscoveredMachine(key, end > 0 ? fullName[..end] : fullName,
            new Endpoint(host, instance->Port), address is not null && IsThisHosts(address), txt);
    }

    private static bool IsThisHosts(IPAddress address) => IPAddress.IsLoopback(address)
        || NetworkInterface.GetAllNetworkInterfaces().SelectMany(i => i.GetIPProperties().UnicastAddresses).Any(a => a.Address.Equals(address));

    // dnsapi.dll, windns.h

    private const uint RequestVersion1 = 1;         // DNS_QUERY_REQUEST_VERSION1
    private const uint RequestPending = 9506;       // DNS_REQUEST_PENDING
    private const uint Success = 0;
    private const ushort PtrRecord = 12;            // DNS_TYPE_PTR
    private const int FreeRecordList = 1;           // DnsFreeRecordList

    [StructLayout(LayoutKind.Sequential)]
    private struct ServiceCancel
    {
        public nint Reserved;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct BrowseRequest
    {
        public uint Version;
        public uint InterfaceIndex;                 // 0: every interface
        public nint QueryName;
        public delegate* unmanaged<uint, nint, DnsRecord*, void> Callback;
        public nint Context;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ResolveRequest
    {
        public uint Version;
        public uint InterfaceIndex;
        public nint QueryName;
        public delegate* unmanaged<uint, nint, ServiceInstance*, void> Callback;
        public nint Context;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ServiceInstance
    {
        public nint InstanceName;
        public nint HostName;
        public uint* Ip4Address;                    // network byte order
        public byte* Ip6Address;
        public ushort Port;
        public ushort Priority;
        public ushort Weight;
        public uint PropertyCount;
        public nint* Keys;
        public nint* Values;
        public uint InterfaceIndex;
    }

    /// <summary>DNS_RECORDW, of whose union only a PTR record's member is read.</summary>
    [StructLayout(LayoutKind.Sequential)]
    private struct DnsRecord
    {
        public DnsRecord* Next;
        public nint Name;
        public ushort Type;
        public ushort DataLength;
        public uint Flags;
        public uint TimeToLive;
        public uint Reserved;
        public nint PtrName;
    }

    [LibraryImport("dnsapi.dll")]
    private static partial uint DnsServiceBrowse(BrowseRequest* request, ServiceCancel* cancel);

    [LibraryImport("dnsapi.dll")]
    private static partial uint DnsServiceResolve(ResolveRequest* request, ServiceCancel* cancel);

    [LibraryImport("dnsapi.dll")]
    private static partial void DnsServiceFreeInstance(ServiceInstance* instance);

    [LibraryImport("dnsapi.dll")]
    private static partial void DnsFree(void* data, int freeType);
}
