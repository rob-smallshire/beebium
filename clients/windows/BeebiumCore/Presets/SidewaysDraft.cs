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

using System.Text.Json;
using System.Text.Json.Nodes;

namespace Beebium.Client.Presets;

/// <summary>What a sideways socket holds.</summary>
/// <param name="Type">"rom", "ram" or "empty".</param>
/// <param name="IsFromMos">The server chose it to go with the MOS, and changes it with the MOS.</param>
public sealed record SocketContent(string Type, string Image = "", bool IsWriteProtected = false, bool IsFromMos = false)
{
    public static SocketContent Empty { get; } = new("empty");
}

/// <summary>A sideways socket as the draft's cartridges make it.</summary>
/// <param name="PointId">Where the cartridge that brings it is fitted; empty for one of the machine's own.</param>
/// <param name="Provider">The cartridge there, by name; empty for none.</param>
public sealed record DraftSocket(string Label, IReadOnlyList<int> Slots, IReadOnlyList<string> Capabilities, string PointId, string PointName, string Provider)
{
    /// <summary>The MOS looks from slot 15 down, so a socket ranks by its highest.</summary>
    public int Priority => Slots.Max();

    /// <summary>Whether there is no socket, for want of a cartridge (client specification 5.9).</summary>
    public bool IsUnfitted => PointId.Length > 0 && Provider.Length == 0;

    public bool Can(string capability) => Capabilities.Contains(capability);
}

/// <summary>The draft's sideways slots by socket (client specification 5.2 and 11). What is set is always written, emptiness too.</summary>
public sealed class SidewaysDraft
{
    private const string Pointer = "/sideways_bank/slots";
    private readonly MachineDraft _draft;

    public SidewaysDraft(MachineDraft draft, PresetSchema schema)
    {
        _draft = draft;
        var extensions = new ExtensionsDraft(draft, schema);
        Sockets = schema.Sockets.Select(socket =>
        {
            if (string.IsNullOrEmpty(socket.ProvidedByPoint))
            {
                return new DraftSocket(socket.Label, socket.Slots, socket.Capabilities, "", "", "");
            }
            var point = schema.Points.FirstOrDefault(p => p.Id == socket.ProvidedByPoint);
            var cartridge = point is null ? null : extensions.Attached(point).Select(i => schema.Extension(i.Name))
                .FirstOrDefault(e => e?.ProvidesSideways is not null);
            return new DraftSocket(socket.Label, socket.Slots, cartridge?.ProvidesSideways?.BankCapabilities ?? socket.Capabilities,
                socket.ProvidedByPoint, point is { DisplayName.Length: > 0 } ? point.DisplayName : socket.ProvidedByPoint,
                cartridge is null ? "" : extensions.DisplayName(cartridge.Name));
        }).OrderByDescending(s => s.Priority).ToList();
    }

    /// <summary>In the order the MOS looks at them.</summary>
    public IReadOnlyList<DraftSocket> Sockets { get; }

    public SocketContent Content(DraftSocket socket) => Read(_draft.Get(Pointer), socket);

    public SocketContent Resolved(DraftSocket socket) => Read(_draft.Resolved(Pointer), socket);

    public bool IsChanged(DraftSocket socket) => Content(socket) != Resolved(socket);

    /// <summary>Where the draft's list has the socket, which is how a diagnostic names it.</summary>
    public int? EntryIndex(DraftSocket socket) => IndexIn(_draft.Get(Pointer), socket);

    /// <summary>The slot the socket is, or would be, written at.</summary>
    public int SlotOf(DraftSocket socket) => Entry(_draft.Get(Pointer), socket) is { } entry ? SlotOf(entry)!.Value : socket.Priority;

    public void Set(DraftSocket socket, SocketContent content)
    {
        var entry = new JsonObject { ["slot"] = SlotOf(socket), ["type"] = content.Type };
        if (content.Type != "empty")
        {
            entry["image_uri"] = content.Image.Length > 0 ? content.Image : null;
        }
        if (content.Type == "ram")
        {
            entry["write_protected"] = content.IsWriteProtected;
        }
        if (content.IsFromMos)
        {
            entry["source"] = "mos";
        }
        var slots = _draft.ArrayAt(Pointer);
        if (IndexIn(slots, socket) is not { } index)
        {
            slots.Add((JsonNode)entry);
        }
        else
        {
            slots[index] = entry;
            // The one entry speaks for the socket, whichever of its slots others named.
            for (var i = slots.Count - 1; i > index; i--)
            {
                if (Answers(socket, slots[i]))
                {
                    slots.RemoveAt(i);
                }
            }
        }
        _draft.Set(Pointer, slots);
    }

    /// <summary>The contents change places. Moved, a ROM is the user's choice and no longer the MOS's.</summary>
    public void Swap(DraftSocket a, DraftSocket b)
    {
        var (first, second) = (Content(a), Content(b));
        Set(a, second with { IsFromMos = false });
        Set(b, first with { IsFromMos = false });
    }

    /// <summary>
    /// Takes the ROMs that go with the MOS from what the server resolved the
    /// draft to (client specification 5.8). Those the user chose stay.
    /// </summary>
    public static bool FollowMos(MachineDraft draft, JsonObject resolved)
    {
        var derived = ((resolved["sideways_bank"] as JsonObject)?["slots"] as JsonArray ?? []).Where(IsFromMos).ToList();
        var slots = draft.ArrayAt(Pointer);
        var isChanged = false;
        for (var i = 0; i < slots.Count; i++)
        {
            if (IsFromMos(slots[i]) && derived.Find(d => SlotOf(d) == SlotOf(slots[i])) is { } answer && !JsonNode.DeepEquals(answer, slots[i]))
            {
                slots[i] = answer.DeepClone();
                isChanged = true;
            }
        }
        if (isChanged)
        {
            draft.Set(Pointer, slots);
        }
        return isChanged;
    }

    private static bool IsFromMos(JsonNode? entry) => MachineDraft.TextOf((entry as JsonObject)?["source"]) == "mos";

    private static int? SlotOf(JsonNode? entry) => (entry as JsonObject)?["slot"] is JsonValue value && value.TryGetValue<int>(out var slot) ? slot : null;

    private static bool Answers(DraftSocket socket, JsonNode? entry) => SlotOf(entry) is { } slot && socket.Slots.Contains(slot);

    private static int? IndexIn(JsonNode? slots, DraftSocket socket)
    {
        var index = (slots as JsonArray)?.ToList().FindIndex(entry => Answers(socket, entry)) ?? -1;
        return index < 0 ? null : index;
    }

    private static JsonObject? Entry(JsonNode? slots, DraftSocket socket) => IndexIn(slots, socket) is { } index ? slots![index]!.AsObject() : null;

    private static SocketContent Read(JsonNode? slots, DraftSocket socket)
    {
        if (Entry(slots, socket) is not { } entry)
        {
            return socket.Can("empty") ? SocketContent.Empty : new(socket.Can("rom") ? "rom" : "ram");
        }
        return new(entry["type"] is { } type ? MachineDraft.TextOf(type) : "empty", MachineDraft.TextOf(entry["image_uri"]),
            entry["write_protected"]?.GetValueKind() == JsonValueKind.True, IsFromMos(entry));
    }
}
