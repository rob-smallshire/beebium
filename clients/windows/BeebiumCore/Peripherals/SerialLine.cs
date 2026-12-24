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

namespace Beebium.Client.Peripherals;

/// <summary>What the machine's own serial port is doing, in a line (client specification 12.4).</summary>
public static class SerialLine
{
    /// <summary>Empty for a machine with no serial port. While the cassette has the ULA its rates are the tape's.</summary>
    public static string For(SerialStatus status)
    {
        var connector = status.Connector.Length > 0 ? status.Connector : "RS423";
        return !status.HasSerialSocket ? ""
            : status.Rs423Selected ? $"{connector}, sending at {status.TxBaud} baud and receiving at {status.RxBaud} baud" : connector;
    }
}
