#!/usr/bin/env python3
# Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
#
# This file is part of Beebium.
#
# Beebium is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. Beebium is distributed in the hope that it will
# be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
# You should have received a copy of the GNU General Public License along with Beebium.
# If not, see <https://www.gnu.org/licenses/>.

"""Decode a returned master-bus-trials.ssd into a report and CSV files.

Usage: decode_results.py DISC_FILEPATH [OUTPUT_DIRPATH]

Reads R.INFO, R.SPD, R.RBK, R.SHD and R.IRQ (key=value text) and the raw
reads D.ROM, D.ACC, D.D0 ... D.D3 and D.IRQ, prints a report that sets each result
against Beebium's model, and writes decode.csv (address, pass, fill, first
read, second read) and readback.csv (register, value written, write
address, read address, value read) to OUTPUT_DIRPATH (default: <disc
name>-results next to the disc).

Needs only the Python standard library and uvx on the PATH.
"""

import csv
import subprocess
import sys
from pathlib import Path

# T1's rows: label, address, ACCCON bits set, Beebium's MHz.
SPEED_ROWS = [
    ("RAM", 0x2000, 0, 2), ("LYNNE", 0x3000, 4, 2), ("SWROM", 0x8000, 0, 2),
    ("MOS", 0xC000, 0, 2), ("HAZEL", 0xC000, 8, 2), ("FRED", 0xFC00, 0, 1),
    ("FREDc", 0xFC00, 0x20, 2), ("JIM", 0xFD00, 0, 1), ("JIMc", 0xFD00, 0x20, 2),
    ("FE00", 0xFE00, 0, 1), ("FE08", 0xFE08, 0, 1), ("FE18", 0xFE18, 0, 1),
    ("FE1C", 0xFE1C, 0, 1), ("FE20", 0xFE20, 0, 2), ("FE24", 0xFE24, 0, 2),
    ("FE28", 0xFE28, 0, 1), ("FE2C", 0xFE2C, 0, 2), ("FE30", 0xFE30, 0, 2),
    ("FE34", 0xFE34, 0, 2), ("FE42", 0xFE42, 0, 1), ("FE62", 0xFE62, 0, 1),
    ("FE80", 0xFE80, 0, 1), ("FE90", 0xFE90, 0, 1), ("FEA0", 0xFEA0, 0, 2),
    ("FEC0", 0xFEC0, 0, 2), ("FEE0", 0xFEE0, 0, 2), ("FEE0i", 0xFEE0, 0x10, 2),
]
ACCCON_BITS = {0x20: "IFJ", 0x10: "ITU", 0x08: "Y", 0x04: "X"}
ROMSEL_BIT_NAMES = ["bank 0", "bank 1", "bank 2", "bank 3", "bit 4", "bit 5", "bit 6", "ANDY"]
ACCCON_BIT_NAMES = ["D", "E", "X", "Y", "ITU", "IFJ", "TST", "IRR"]
# T2's decode ranges, in the order read.
DECODE_RANGES = [(0xFE00, 0xFE0F), (0xFE18, 0xFE3F), (0xFE80, 0xFEDF)]
PASSES = [("Mode 7", 0x5A), ("Mode 7", 0xA5), ("Mode 0", 0x5A), ("Mode 0", 0xA5)]
# T3's probes: (group, name).
PROBES = [("main RAM", "LDA &3000"), ("main RAM", "JMP (&3000)"), ("main RAM", "STA &3000"),
          ("HAZEL", "LDA &3000 at &C000"), ("HAZEL", "LDA &3000 at &DFFC"),
          ("HAZEL", "JMP (&3000) at &DFFD"), ("HAZEL", "STA &3000 at &C002"),
          ("straddle", "opcode at &BFFF, operand at &C000"),
          ("straddle", "opcode at &BFFE, operand ends at &C000")]
# T4: Beebium's reads for (sled, timer start), p = 2..9. MOS 3.20 and 3.50
# give the same, and so did a real Master (results/2026-11-30-master-bobblen).
IRQ_BEEBIUM = {
    (0, 20): [0x14, 0x14, 0x13, 0x13, 0x12, 0x12, 0x11, 0x11],
    (0, 21): [0xFF, 0xFF, 0x15, 0x15, 0x14, 0x14, 0x13, 0x13],
    (0, 22): [0x00, 0x00, 0xFF, 0xFF, 0x16, 0x16, 0x15, 0x15],
    (1, 20): [0x14, 0x13, 0x13, 0x12, 0x12, 0x11, 0x11, 0x10],
    (1, 21): [0x00, 0xFF, 0xFF, 0x15, 0x15, 0x14, 0x14, 0x13],
    (1, 22): [0x00, 0x00, 0xFF, 0xFF, 0x16, 0x16, 0x15, 0x15],
}
CONFIGS = [("x0e0", "X0 E0"), ("x0e1", "X0 E1"), ("x1e0", "X1 E0"), ("x1e1", "X1 E1")]
# With Y set, as Beebium, B2, beebjit and jsbeeb have it (Y suppresses E:
# (Y and X) or (not Y and E)), as a real Master measured, and as Acorn's
# description, B-Em, BeebEm and MAME have it (E acts for code in HAZEL).
SHADOW_BEEBIUM = {"x0e0": "MMM MMMM MM", "x0e1": "MMM MMMM MM",
                  "x1e0": "LLL LLLL LL", "x1e1": "LLL LLLL LL"}
SHADOW_E_IN_HAZEL = {"x0e0": "MMM MMMM MM", "x0e1": "MMM LLLL MM",
                     "x1e0": "LLL LLLL LL", "x1e1": "LLL LLLL LL"}


def read_file(disc_filepath, name):
    """Return the bytes of a file on the disc, or None if it is absent."""
    result = subprocess.run(
        ["uvx", "--from", "oaknut-disc>=12.10.0", "oaknut-disc", "cat", f"{disc_filepath}:{name}"],
        capture_output=True)
    if result.returncode != 0:
        return None
    return result.stdout


def parse_keys(data):
    values = {}
    for raw_line in (data or b"").split(b"\r"):
        line = raw_line.decode("ascii", "replace").strip("\n")
        if "=" in line:
            key, value = line.split("=", 1)
            values.setdefault(key, value)
    return values


def report_speeds(values):
    print("\n1. Bus speeds: 256 reads of each address, against RAM at &2000")
    reference = values.get("us_RAM")
    if reference is None:
        print("  not run")
        return
    reference = int(reference)
    differ = []
    print(f"  {'row':6} {'address':10} {'us':>5} {'extra 2 MHz cycles/read':>24}  MHz  Beebium")
    for label, address, bits, beebium_mhz in SPEED_ROWS:
        raw = values.get(f"us_{label}")
        if raw is None:
            print(f"  {label:6} not run")
            continue
        us = int(raw)
        extra = (us - reference) * 2 / 256
        mhz = 1 if extra >= 0.5 else 2
        flags = "+".join(name for bit, name in ACCCON_BITS.items() if bits & bit)
        where = f"&{address:04X}" + (f" {flags}" if flags else "")
        mark = "" if mhz == beebium_mhz else "  <-- differs"
        print(f"  {label:6} {where:10} {us:5} {extra:24.2f}  {mhz:3}  {beebium_mhz:7}{mark}")
        if mhz != beebium_mhz:
            differ.append(label)
    print("  All as Beebium has them." if not differ else f"  Not as Beebium: {', '.join(differ)}")


def readback_rows(data, register, base, count, values):
    rows = []
    for index in range(min(count, len(data or b""))):
        written = values[index]
        rows.append((register, written, base + ((index >> 2) & 3), base + (index & 3), data[index]))
    return rows


def report_register(name, rows, mask, bit_names):
    if not rows:
        print(f"  {name}: not run")
        return
    follows = mask
    for _, written, _, _, read in rows:
        follows &= ~(written ^ read) & 0xFF
    print(f"  {name}: bits that read back as written: &{follows:02X} (of &{mask:02X} tested)")
    for bit in range(8):
        if not mask & (1 << bit) or follows & (1 << bit):
            continue
        ones = sum(1 for _, _, _, _, read in rows if read & (1 << bit))
        print(f"    {bit_names[bit]} (bit {bit}) reads 1 in {ones} of {len(rows)}")
    by_write = {}
    for _, written, write_address, read_address, read in rows:
        if (written ^ read) & follows:
            by_write.setdefault((write_address, read_address), 0)
            by_write[(write_address, read_address)] += 1
    for (write_address, read_address), count in sorted(by_write.items()):
        print(f"    written at &{write_address:04X}, read at &{read_address:04X}: "
              f"{count} differ in the following bits")


def report_readback(disc_filepath, values, output_dirpath):
    print("\n2a. ROMSEL and ACCCON read back (written through one mirror, read through another)")
    romsel = read_file(disc_filepath, "D.ROM")
    acccon = read_file(disc_filepath, "D.ACC")
    acccon_values = [(i & 0x3F) | ((i & 0x40) << 1) for i in range(128)]
    rows = readback_rows(romsel, "ROMSEL", 0xFE30, 256, list(range(256)))
    report_register("ROMSEL", rows, 0xFF, ROMSEL_BIT_NAMES)
    acc_rows = readback_rows(acccon, "ACCCON", 0xFE34, 128, acccon_values)
    report_register("ACCCON", acc_rows, 0xBF, ACCCON_BIT_NAMES)
    print("  Beebium: ROMSEL bits 0-3 and 7 read back as written and bits 4-6 read 0;"
          " every ACCCON bit reads back; through every mirror.")
    if rows or acc_rows:
        csv_filepath = output_dirpath / "readback.csv"
        with csv_filepath.open("w", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(["register", "written", "write_address", "read_address", "read"])
            writer.writerows(rows + acc_rows)
        print(f"  (every value is in {csv_filepath})")


def report_decode(disc_filepath, values, output_dirpath):
    print("\n2b. What SHEILA reads with one byte filling screen memory (two reads each)")
    addresses = [a for low, high in DECODE_RANGES for a in range(low, high + 1)]
    count = len(addresses)
    passes = [read_file(disc_filepath, f"D.D{k}") for k in range(4)]
    if not all(p is not None and len(p) >= 2 * count for p in passes):
        print("  not run")
        return
    rows = []
    print("  address   " + "  ".join(f"{mode} &{fill:02X}" for mode, fill in PASSES) + "   reads")
    for index, address in enumerate(addresses):
        cells = []
        stale_all = True
        stale_none = True
        for k, (mode, fill) in enumerate(PASSES):
            first, second = passes[k][index], passes[k][count + index]
            rows.append((f"&{address:04X}", mode, f"&{fill:02X}", first, second))
            for value in (first, second):
                stale_all &= value == fill
                stale_none &= value != fill
            cells.append(f"{first:02X} {second:02X}")
        kind = "stale bus" if stale_all else "decoded" if stale_none else "mixed"
        print(f"  &{address:04X}     " + "      ".join(cells) + f"   {kind}")
    csv_filepath = output_dirpath / "decode.csv"
    with csv_filepath.open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["address", "mode", "fill", "first", "second"])
        writer.writerows(rows)
    print(f"  (every read is in {csv_filepath})")
    if values.get("groups"):
        print(f"  By four: {values['groups']}")


def report_shadow(values):
    print("\n3. The shadow window, with Y set (M main RAM, L LYNNE, B both, ? neither,"
          " ! a pointer moved, - no sideways RAM)")
    print(f"  Sideways RAM bank used for the straddling probes: {values.get('swr_bank', '?')}")
    rows = {}
    for key, title in CONFIGS:
        line = next((v for k, v in values.items() if k == "show" and v.startswith(title)), None)
        shows = [v for v in values.get("_shows", []) if v.startswith(title)]
        line = shows[0] if shows else line
        if line is None:
            print(f"  {title}: not run")
            continue
        got = line.split(": ", 1)[1]
        rows[key] = got
        notes = []
        if got == SHADOW_BEEBIUM[key]:
            notes.append("as Beebium and B2/beebjit (Y suppresses E)")
        if got == SHADOW_E_IN_HAZEL[key]:
            notes.append("as B-Em/BeebEm (E acts in HAZEL)")
        print(f"  {title}: {got}   {', '.join(notes) if notes else '<-- neither model'}")
    print("  Columns: main RAM (LDA, JMP (ind), STA); HAZEL (LDA at &C000, LDA at &DFFC,")
    print("  JMP (&3000) at &DFFD, STA at &C002); opcode at &BFFF, opcode at &BFFE.")
    for key, _ in CONFIGS:
        for p, (group, name) in enumerate(PROBES):
            raw = values.get(f"{key}_{p}")
            if raw:
                res, main, lynne = (int(v) for v in raw.split(","))
                if group == "straddle" and key == "x0e1":
                    print(f"    X0 E1 {name}: A=&{res:02X}, main &3000=&{main:02X}, "
                          f"LYNNE &3000=&{lynne:02X}")


def report_irq(disc_filepath, values):
    print("\n4. IRQ entry: timer 1's low byte read p cycles into the IRQ1V handler")
    data = read_file(disc_filepath, "D.IRQ")
    if data is None or len(data) < 96:
        print("  not run")
        return
    print(f"  Signature &{values.get('signature', '?')}; runs without an IRQ: "
          f"{values.get('missed', '?')}; each run repeated alike: "
          f"{'yes' if values.get('repeatable') == '1' else 'NO'}")
    print(f"  {'sled':5} {'n':>2}   p=2  3  4  5  6  7  8  9      Beebium")
    shifts = None
    for sled in range(2):
        for start in range(20, 23):
            base = (sled * 3 + start - 20) * 16
            got = [data[base + 2 * k] for k in range(8)]
            want = IRQ_BEEBIUM[(sled, start)]
            print(f"  {('NOP', 'BIT zp')[sled]:6} {start:2}   "
                  + " ".join(f"{v:02X}" for v in got) + "      "
                  + " ".join(f"{v:02X}" for v in want))
            fits = {shift for shift in range(-4, 5)
                    if all(got[k] == want[k + shift] for k in range(8) if 0 <= k + shift < 8)}
            shifts = fits if shifts is None else shifts & fits
    if shifts == {0}:
        print("  As Beebium: the CPU enters IRQ in the cycles Beebium charges.")
    elif shifts and 0 not in shifts:
        for shift in sorted(shifts):
            print(f"  The reads match Beebium's {abs(shift)} pad cycle(s) "
                  f"{'later' if shift > 0 else 'earlier'}: the Master takes {abs(shift)} 2 MHz "
                  f"cycle(s) {'more' if shift > 0 else 'less'} to reach the handler.")
    else:
        print(f"  No single shift explains the difference (fits: {sorted(shifts or [])}).")


def parse_with_shows(data):
    values = parse_keys(data)
    values["_shows"] = [line.split("=", 1)[1]
                        for line in (data or b"").decode("ascii", "replace").split("\r")
                        if line.startswith("show=")]
    return values


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    disc_filepath = Path(sys.argv[1]).resolve()
    if not disc_filepath.exists():
        sys.exit(f"{disc_filepath} does not exist.")
    output_dirpath = (Path(sys.argv[2]) if len(sys.argv) > 2
                      else disc_filepath.with_name(disc_filepath.stem + "-results"))
    output_dirpath.mkdir(parents=True, exist_ok=True)

    print(f"Master 128 bus and paging trials: results from {disc_filepath.name}")
    info = parse_keys(read_file(disc_filepath, "R.INFO"))
    if not info:
        sys.exit("The disc holds no results (R.INFO is missing).")
    print(f"  MOS type {info.get('mos_type')}; sum of &E000-&FBFF "
          f"&{int(info.get('mos_sum_e000_fbff', '0')):X}; at the start ACCCON "
          f"&{int(info.get('acccon', '0')):02X}, ROMSEL &{int(info.get('romsel', '0')):02X} "
          f"(&F4 &{int(info.get('romsel_copy', '0')):02X}); anything in a cartridge socket "
          f"or on the 1 MHz bus: {info.get('cartridge_or_1mhz_bus')}")
    report_speeds(parse_keys(read_file(disc_filepath, "R.SPD")))
    report_readback(disc_filepath, None, output_dirpath)
    report_decode(disc_filepath, parse_keys(read_file(disc_filepath, "R.RBK")), output_dirpath)
    report_shadow(parse_with_shows(read_file(disc_filepath, "R.SHD")))
    report_irq(disc_filepath, parse_keys(read_file(disc_filepath, "R.IRQ")))


if __name__ == "__main__":
    main()
